// bsc#1284494: Refreshing a repo that offers a renewed version of a trusted key must pass the
// renewed key on to rpm, even though the trusted key is not expired.
#include <boost/test/unit_test.hpp>

#include "KeyRenewalFixture.h"

using namespace zypp;
using namespace keyrenewal;

BOOST_AUTO_TEST_CASE(refresh_passes_renewed_key_to_rpm)
{
  TestSetup test { scratchTarget() };
  test.target();	// initializes the target; connects the rpm key signal receiver
  KeyRingTestReceiver keyring_callbacks;

  PublicKey v1( dataDir()/"key-v1.asc" ), v2( dataDir()/"key-v2.asc" );
  KeyRing_Ptr ring = getZYpp()->keyRing();

  // The user trusts v1 (silent import: only zypp's trusted ring, rpm stays empty).
  ring->multiKeyImport( dataDir()/"key-v1.asc", true );
  BOOST_REQUIRE( rpmKeys( test ).empty() );

  // A repo that offers the key the user already trusts: nothing must be passed on to rpm.
  filesystem::TmpDir sameDir;
  copyRepo( sameDir.path(), dataDir()/"key-v1.asc" );
  loadRepo( test, sameDir.path(), "unchanged" );
  BOOST_CHECK( rpmKeys( test ).empty() );
  BOOST_CHECK_EQUAL( ring->trustedPublicKeyData( v1.id() ).created(), v1.created() );

  // Another repo offers the renewed key v2.
  filesystem::TmpDir repoDir;
  copyRepo( repoDir.path(), dataDir()/"key-v2.asc" );
  loadRepo( test, repoDir.path() );	// refresh + build cache: fetches the repo keys

  checkRpmHoldsOnly( test, v2 );
  BOOST_CHECK_EQUAL( ring->trustedPublicKeyData( v2.id() ).created(), v2.created() );

  checkNoQuestions( keyring_callbacks );
}
