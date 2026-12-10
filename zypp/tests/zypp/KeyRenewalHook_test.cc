// bsc#1289557: Before a package is installed, an expired trusted key must be renewed from the repo,
// even though the repo metadata did not change since the last refresh.
#include <boost/test/unit_test.hpp>

#include <zypp/target/private/keyrefresh_p.h>

#include "KeyRenewalFixture.h"

using namespace zypp;
using namespace keyrenewal;

BOOST_AUTO_TEST_CASE(hook_renews_expired_key)
{
  TestSetup test { scratchTarget() };
  test.target();	// initializes the target; connects the rpm key signal receiver
  KeyRingTestReceiver keyring_callbacks;

  PublicKey v0( dataDir()/"key-v0.asc" ), v2( dataDir()/"key-v2.asc" );
  KeyRing_Ptr ring = getZYpp()->keyRing();

  // The user trusts v0, which has expired. Silent import: only zypp's trusted ring, rpm stays empty.
  ring->multiKeyImport( dataDir()/"key-v0.asc", true );
  BOOST_REQUIRE( rpmKeys( test ).empty() );
  BOOST_REQUIRE( target::keyNeedsRefresh( ring->trustedPublicKeyData( v0.id() ), v0.id() ) );

  // The repo still offers v0 when it is refreshed; nothing to renew yet.
  filesystem::TmpDir repoDir;
  copyRepo( repoDir.path(), dataDir()/"key-v0.asc" );
  loadRepo( test, repoDir.path() );
  BOOST_REQUIRE( rpmKeys( test ).empty() );

  // The vendor renews the key without touching the metadata. No refresh happens.
  BOOST_REQUIRE_EQUAL( filesystem::copy( dataDir()/"key-v2.asc", repoDir.path()/"repodata/repomd.xml.key" ), 0 );

  // Install time: the package is provided (here: the fixture file), the hook looks at its signing key.
  target::KeyRefreshTracker tracker;
  target::refreshExpiringKey( repoPackage(), ManagedFile( repoDir.path()/"x86_64/pkg.rpm" ), tracker );

  checkRpmHoldsOnly( test, v2 );
  BOOST_CHECK_EQUAL( ring->trustedPublicKeyData( v2.id() ).created(), v2.created() );
  BOOST_CHECK( ! tracker.firstTime( v0.id(), "renewal" ) );	// the attempt was recorded

  checkNoQuestions( keyring_callbacks );
}
