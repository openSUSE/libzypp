#ifndef ZYPP_TESTS_KEYRENEWALFIXTURE_H
#define ZYPP_TESTS_KEYRENEWALFIXTURE_H

#include <list>
#include <set>
#include <string>

#include <boost/test/unit_test.hpp>

#include <tests/lib/TestSetup.h>
#include <zypp/PathInfo.h>
#include <zypp/Edition.h>
#include <zypp/KeyRing.h>
#include <zypp/target/rpm/RpmDb.h>
#include <zypp-common/PublicKey.h>

#include "KeyRingTestReceiver.h"

namespace keyrenewal
{
  using namespace zypp;

  /** Fixture data: three versions of one key and a signed repo (see data/KeyRenewal/readme.md). */
  inline Pathname dataDir()
  { return Pathname( TESTS_SRC_DIR ) / "zypp/data/KeyRenewal"; }

  /** The key as rpm names it: gpg-pubkey-<version>-<release>. */
  inline Edition editionOf( const PublicKey & key_r )
  { return Edition( key_r.gpgPubkeyVersion(), key_r.gpgPubkeyRelease() ); }

  /** Copy a fixture repo ("repo" or "repo-sub") to \a dest_r; \a keyFile_r becomes its repodata/repomd.xml.key. */
  inline void copyRepo( const Pathname & dest_r, const Pathname & keyFile_r, const char * repoName_r = "repo" )
  {
    BOOST_REQUIRE_EQUAL( filesystem::copy_dir_content( dataDir()/repoName_r, dest_r ), 0 );
    BOOST_REQUIRE_EQUAL( filesystem::copy( keyFile_r, dest_r/"repodata/repomd.xml.key" ), 0 );
  }

  ///////////////////////////////////////////////////////////////////
  // Tests with a scratch target
  ///////////////////////////////////////////////////////////////////

  /** A scratch target for a key renewal test; no keys preloaded from the system.
   * Use it as the first local variable of the test case, so it is destroyed last:
   * \code
   *   TestSetup test { scratchTarget() };
   * \endcode
   * Only one per test binary: the zypp keyring belongs to the process and a new
   * TestSetup does not reset it. Put a new test case into its own file.
   */
  inline TestSetup scratchTarget()
  {
    static bool used = false;
    BOOST_REQUIRE_MESSAGE( ! used, "scratchTarget() is supported once per test binary: the zypp keyring "
                                   "belongs to the process and is not reset. Put the new test case into its own file." );
    used = true;

    TestSetup ret { Arch_x86_64, TSO_REPO_DEFAULT_GPG };
    getZYpp()->keyRing()->allowPreload( false );
    BOOST_REQUIRE_MESSAGE( getZYpp()->keyRing()->trustedPublicKeyData().empty(),
                           "scratchTarget(): the zypp trusted keyring is not empty." );
    return ret;
  }

  /** The gpg-pubkeys in rpm. */
  inline std::set<Edition> rpmKeys( TestSetup & test_r )
  { return test_r.target().rpmDb().pubkeyEditions(); }

  /** Add the repo at \a dir_r as \a alias_r and load it (refresh and build the cache). */
  inline void loadRepo( TestSetup & test_r, const Pathname & dir_r, const std::string & alias_r = "renewal" )
  {
    RepoInfo repo;
    repo.setAlias( alias_r );
    repo.setBaseUrl( dir_r.asDirUrl() );
    test_r.loadRepo( repo );
  }

  /** The fixture package pkg-test42 from the repo (not the installed one). */
  inline PoolItem repoPackage()
  {
    PoolItem pi;
    for ( const auto & p : ResPool::instance().byName( "pkg-test42" ) )
      if ( ! p.isSystem() ) pi = p;
    BOOST_REQUIRE( pi );
    return pi;
  }

  /** Check that rpm holds exactly one key, and that it is \a key_r: same fingerprint and the same
   * newest user id self-signature (zypp's created()) and expiry. The release rpm gives the key
   * (gpg-pubkey-<version>-<release>) is not compared: how rpm computes it depends on the rpm version.
   */
  inline void checkRpmHoldsOnly( TestSetup & test_r, const PublicKey & key_r )
  {
    const std::list<PublicKey> rpmPubkeys { test_r.target().rpmDb().pubkeys() };
    BOOST_REQUIRE_EQUAL( rpmPubkeys.size(), 1 );
    const PublicKey & rpmKey { rpmPubkeys.front() };
    BOOST_TEST_MESSAGE( "rpm holds " << rpmKey << ", zypp expects release " << key_r.gpgPubkeyRelease() );
    BOOST_CHECK_EQUAL( rpmKey.fingerprint(), key_r.fingerprint() );
    BOOST_CHECK_EQUAL( rpmKey.created(), key_r.created() );
    BOOST_CHECK_EQUAL( rpmKey.expires(), key_r.expires() );
  }

  /** The user was not asked anything. */
  inline void checkNoQuestions( const KeyRingTestReceiver & receiver_r )
  {
    BOOST_CHECK( ! receiver_r.askedAcceptKey() );
    BOOST_CHECK( ! receiver_r.askedAcceptUnknownKey() );
    BOOST_CHECK( ! receiver_r.askedAcceptVerFailed() );
    BOOST_CHECK( ! receiver_r.askedAcceptUnsignedFile() );
  }
}

#endif
