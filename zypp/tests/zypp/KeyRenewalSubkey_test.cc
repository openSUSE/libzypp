// bsc#1284494, bsc#1289557: The signing subkey of a trusted key expired and the vendor renewed it.
// The primary key never expires and the creation date of the key does not change, only the expiry
// of the subkey does. rpm refuses packages signed by the expired subkey, so the renewed key
// must reach rpm before such a package is installed.
#include <boost/test/unit_test.hpp>

#include <zypp/target/private/keyrefresh_p.h>

#include "KeyRenewalFixture.h"

using namespace zypp;
using namespace keyrenewal;

static Date subkeyExpires( const PublicKeyData & key_r )
{
  BOOST_REQUIRE( key_r.hasSubkeys() );
  return (*key_r.subkeys().begin()).expires();
}

BOOST_AUTO_TEST_CASE(hook_renews_expired_subkey)
{
  TestSetup test { scratchTarget() };
  test.target();	// initializes the target; connects the rpm key signal receiver
  KeyRingTestReceiver keyring_callbacks;

  PublicKey v0( dataDir()/"sub-v0.asc" ), v1( dataDir()/"sub-v1.asc" );
  BOOST_REQUIRE_EQUAL( v0.fingerprint(), v1.fingerprint() );
  BOOST_REQUIRE_EQUAL( v0.expires(), Date() );			// the primary key never expires
  BOOST_REQUIRE_EQUAL( v0.created(), v1.created() );		// the creation date does not tell...
  BOOST_REQUIRE( subkeyExpires( v0.keyData() ) < subkeyExpires( v1.keyData() ) );
  const std::string subkeyId { (*v0.subkeys().begin()).id() };
  KeyRing_Ptr ring = getZYpp()->keyRing();

  // The user trusts v0, whose subkey has expired. Silent import: only zypp's trusted ring, rpm stays empty.
  ring->multiKeyImport( dataDir()/"sub-v0.asc", true );
  BOOST_REQUIRE( rpmKeys( test ).empty() );
  BOOST_REQUIRE( target::keyNeedsRefresh( ring->trustedPublicKeyData( subkeyId ), subkeyId ) );

  // The repo still offers v0 when it is refreshed; nothing to renew yet.
  filesystem::TmpDir repoDir;
  copyRepo( repoDir.path(), dataDir()/"sub-v0.asc", "repo-sub" );
  loadRepo( test, repoDir.path() );
  BOOST_REQUIRE( rpmKeys( test ).empty() );

  const PoolItem pi { repoPackage() };

  // A broken renewal: the repo offers the key with an invalid subkey binding signature. The hook
  // fetches it, but gpg drops the invalid signature, so neither the trusted ring nor rpm may change.
  BOOST_REQUIRE_EQUAL( filesystem::copy( dataDir()/"sub-r2-badbinding.asc", repoDir.path()/"repodata/repomd.xml.key" ), 0 );
  {
    target::KeyRefreshTracker tracker;
    target::refreshExpiringKey( pi, ManagedFile( repoDir.path()/"x86_64/pkg.rpm" ), tracker );
    BOOST_CHECK( ! tracker.firstTime( v0.id(), "renewal" ) );	// it was tried
    BOOST_CHECK( rpmKeys( test ).empty() );
    BOOST_CHECK_EQUAL( subkeyExpires( ring->trustedPublicKeyData( subkeyId ) ), subkeyExpires( v0.keyData() ) );
  }

  // The vendor renews the subkey without touching the metadata. No refresh happens.
  BOOST_REQUIRE_EQUAL( filesystem::copy( dataDir()/"sub-v1.asc", repoDir.path()/"repodata/repomd.xml.key" ), 0 );

  // Install time (a new commit, so a new tracker): the package (signed by the subkey) is provided,
  // the hook looks at its signing key.
  target::KeyRefreshTracker tracker;
  target::refreshExpiringKey( pi, ManagedFile( repoDir.path()/"x86_64/pkg.rpm" ), tracker );

  // rpm holds exactly this key, with the renewed subkey. Do not compare the release (editionOf):
  // how rpm derives it depends on the rpm version (e.g. the newest signature of any kind including
  // subkey bindings, or the creation time of the primary key), zypp takes the user id
  // self-signature only, and they differ for a subkey-only renewal.
  BOOST_REQUIRE_EQUAL( rpmKeys( test ).size(), 1 );
  const std::list<PublicKey> rpmPubkeys { test.target().rpmDb().pubkeys() };
  BOOST_REQUIRE_EQUAL( rpmPubkeys.size(), 1 );
  BOOST_CHECK_EQUAL( rpmPubkeys.front().fingerprint(), v1.fingerprint() );
  BOOST_CHECK_EQUAL( subkeyExpires( rpmPubkeys.front().keyData() ), subkeyExpires( v1.keyData() ) );

  BOOST_CHECK_EQUAL( subkeyExpires( ring->trustedPublicKeyData( subkeyId ) ), subkeyExpires( v1.keyData() ) );
  BOOST_CHECK( ! target::keyNeedsRefresh( ring->trustedPublicKeyData( subkeyId ), subkeyId ) );
  BOOST_CHECK( ! tracker.firstTime( v0.id(), "renewal" ) );	// the attempt was recorded

  checkNoQuestions( keyring_callbacks );
}
