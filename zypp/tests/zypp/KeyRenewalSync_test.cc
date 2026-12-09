// bsc#1284494, bsc#1289557: Once a renewed key reached rpm, syncing rpm and the zypp trusted keyring
// must not touch the key in rpm, and both must still hold the renewed key afterwards.
// The sync matches keys by their rpm name (gpg-pubkey-<version>-<release>), but how rpm computes the
// release depends on the rpm version, so zypp may name the key differently (rpm 4.18). Then
// SYNC_TO_KEYRING deletes the key from the zypp keyring and imports it again from rpm. That is
// known and harmless, so for the zypp keyring only the result is checked.
#include <chrono>
#include <set>
#include <sstream>
#include <string>
#include <thread>

#include <boost/test/unit_test.hpp>

#include <tests/lib/TestSetup.h>
#include <zypp/KeyRing.h>
#include <zypp/target/rpm/RpmDb.h>

#include "KeyRingTestReceiver.h"
#include "KeyRenewalFixture.h"

using namespace zypp;
using namespace keyrenewal;
using target::rpm::RpmDb;

static TestSetup test( TestSetup::initLater );
struct TestInit {
  TestInit() {
    test = TestSetup( Arch_x86_64, TSO_REPO_DEFAULT_GPG );
    getZYpp()->keyRing()->allowPreload( false );
  }
  ~TestInit() { test.reset(); }
};
BOOST_GLOBAL_FIXTURE( TestInit );

/** The gpg-pubkey headers in rpm as "<edition>@<record number>@<install time>".
 * A key rpm erased and imported again gets a new install time (see syncAndCheck) or record number.
 */
static std::set<std::string> rpmKeyRecords()
{
  std::set<std::string> ret;
  auto it = test.target().rpmDb().dbConstIterator();
  for ( it.findByName( "gpg-pubkey" ); *it; ++it )
    ret.insert( it->tag_edition().asString()
                + "@" + str::numstring( it.dbHdrNum() )
                + "@" + str::numstring( Date::ValueType( it->tag_installtime() ) ) );
  return ret;
}

static std::string asString( const std::set<std::string> & set_r )
{
  std::ostringstream str;
  for ( const std::string & el : set_r )
    str << " " << el;
  return str.str();
}

/** rpm still holds the records \a records_r, and rpm and the zypp trusted keyring both hold \a key_r. */
static void checkUntouched( const std::string & step_r, const PublicKey & key_r, const std::set<std::string> & records_r )
{
  const std::set<std::string> records { rpmKeyRecords() };
  BOOST_CHECK_MESSAGE( records == records_r, step_r << ": rpm changed from" << asString( records_r ) << " to" << asString( records ) );

  const std::list<PublicKey> rpmPubkeys { test.target().rpmDb().pubkeys() };
  BOOST_REQUIRE_MESSAGE( rpmPubkeys.size() == 1, step_r << ": rpm holds " << rpmPubkeys.size() << " keys" );
  BOOST_CHECK_MESSAGE( rpmPubkeys.front().fingerprint() == key_r.fingerprint(), step_r << ": rpm holds " << rpmPubkeys.front() );
  BOOST_CHECK_MESSAGE( rpmPubkeys.front().created() == key_r.created(), step_r << ": rpm holds " << rpmPubkeys.front() );

  const PublicKeyData trusted { getZYpp()->keyRing()->trustedPublicKeyData( key_r.id() ) };
  BOOST_REQUIRE_MESSAGE( bool(trusted), step_r << ": the key is no longer trusted" );
  BOOST_CHECK_MESSAGE( trusted.fingerprint() == key_r.fingerprint(), step_r << ": trusted is " << trusted );
  BOOST_CHECK_MESSAGE( trusted.created() == key_r.created(), step_r << ": trusted is " << trusted );
  BOOST_CHECK_MESSAGE( trusted.expires() == key_r.expires(), step_r << ": trusted is " << trusted );
}

/** Sync in \a mode_r and check nothing changed. Waits a second first: rpm stores the install time in seconds. */
static void syncAndCheck( RpmDb::SyncTrustedKeyBits mode_r, const std::string & step_r, const PublicKey & key_r, const std::set<std::string> & records_r )
{
  std::this_thread::sleep_for( std::chrono::seconds( 1 ) );
  test.target().rpmDb().syncTrustedKeys( mode_r );
  checkUntouched( step_r, key_r, records_r );
}

BOOST_AUTO_TEST_CASE(sync_leaves_renewed_key_alone)
{
  test.target();	// initializes the target; connects the rpm key signal receiver
  KeyRingTestReceiver keyring_callbacks;

  PublicKey v2( dataDir()/"key-v2.asc" );
  KeyRing_Ptr ring = getZYpp()->keyRing();

  // Like KeyRenewalRefresh_test: the user trusts v1, a refresh brings the renewed key v2 to rpm.
  ring->multiKeyImport( dataDir()/"key-v1.asc", true );
  BOOST_REQUIRE( test.target().rpmDb().pubkeyEditions().empty() );
  filesystem::TmpDir repoDir;
  copyRepo( repoDir.path(), dataDir()/"key-v2.asc" );
  RepoInfo repo;
  repo.setAlias( "renewal" );
  repo.setBaseUrl( repoDir.path().asDirUrl() );
  test.loadRepo( repo );

  const std::set<std::string> records { rpmKeyRecords() };
  BOOST_TEST_MESSAGE( "rpm holds" << asString( records ) << ", zypp names the key gpg-pubkey-" << v2.gpgPubkeyEdition() );
  checkUntouched( "after refresh", v2, records );

  // Information only: the sync relies on rpm and zypp naming the key the same way.
  BOOST_WARN_MESSAGE( test.target().rpmDb().pubkeyEditions() == std::set<Edition>( { v2.gpgPubkeyEdition() } ),
                      "rpm and zypp name the key differently" );

  syncAndCheck( RpmDb::SYNC_BOTH,         "SYNC_BOTH",         v2, records );
  syncAndCheck( RpmDb::SYNC_TO_KEYRING,   "SYNC_TO_KEYRING",   v2, records );
  syncAndCheck( RpmDb::SYNC_FROM_KEYRING, "SYNC_FROM_KEYRING", v2, records );
  syncAndCheck( RpmDb::SYNC_BOTH,         "SYNC_BOTH again",   v2, records );

  BOOST_CHECK( ! keyring_callbacks.askedAcceptKey() );
  BOOST_CHECK( ! keyring_callbacks.askedAcceptUnknownKey() );
  BOOST_CHECK( ! keyring_callbacks.askedAcceptVerFailed() );
  BOOST_CHECK( ! keyring_callbacks.askedAcceptUnsignedFile() );
}
