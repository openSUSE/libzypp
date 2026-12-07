// Reproducer for bsc#1290573: sporadic zypper crash in `zypper in -t pattern <name>`
//
// THE BUG
// -------
// sat::Solvable::SplitIdent strips an explicit kind prefix ("pattern:foo")
// by creating an IdString from a pointer into libsolv's own string space:
//
//   _name = IdString( ::strchr( _ident.c_str(), ':' )+1 );
//
// IdString::c_str() returns a pointer into pool->ss.stringspace, the single
// char buffer holding all pool strings ('\0' separated). If "foo" is not yet
// in the pool, stringpool_strn2id() (libsolv/src/strpool.c) must append it:
//
//   ss->stringspace = solv_extend( ss->stringspace, ss->sstrings, len+1, ... ); // may realloc
//   memcpy( ss->stringspace + ss->sstrings, str, len );                         // reads str
//
// If solv_extend() reallocs and the buffer moves, `str` still points into
// the old, freed buffer and memcpy() reads freed memory. With a large pool
// the buffer is a mmap'ed chunk, glibc moves it with mremap() and the old
// range is unmapped: zypper gets SIGSEGV.
//
// The fix (IdString.cc) copies any argument pointing into the string space
// before passing it to libsolv.
//
// WHEN DOES LIBSOLV REALLOC?
// --------------------------
// The string space grows in blocks (STRINGSPACE_BLOCK == 65535, used as a bit
// mask, so blocks are 64 KiB). solv_extend() only reallocs if the appended
// string does not fit into the current block, i.e. if the append crosses a
// 64 KiB boundary. Most appends don't, so the bug is rare. (For pools > 2 MiB
// libsolv uses an even coarser granularity; the test pool here is small.)
//
// So the test pads the string space with unique dummy strings until it ends
// 2 bytes before a block boundary right after "pattern:<name>" was added.
// Appending "<name>" (at least 3 bytes incl. '\0') then must realloc.
//
// HOW IS THE ERROR DETECTED?
// --------------------------
// Whether realloc() moves the buffer is glibc's choice (it may grow in place).
// If it moves a small heap block, the freed memory usually stays mapped and
// keeps the old bytes, so the copy silently "works" and the checks below
// pass even without the fix. Only a memory checker reliably reports the
// invalid read: valgrind always moves the buffer on realloc and flags any
// access to the freed block. Therefore CMakeLists.txt also runs this test
// under valgrind (SplitIdent_valgrind_test, --error-exitcode=1) if valgrind
// is available. The plain test still checks the results are correct.

#include <iostream>
#include <string>
#include <boost/test/unit_test.hpp>

#include <zypp-core/base/LogTools.h>
#include <zypp/Capability.h>
#include <zypp/ResKind.h>
#include <zypp/sat/Pool.h>
#include <zypp/sat/Solvable.h>
#include <tests/lib/TestSetup.h>

// We need libsolv's Pool/Stringpool struct to inspect the string space.
extern "C"
{
#include <solv/pool.h>
}

#define BOOST_TEST_MODULE SplitIdent

using namespace zypp;

// An empty pool (no repos loaded) keeps the string space small and the
// padding below predictable.
static TestSetup test( TestSetup::initLater );
struct TestInit {
  TestInit() {
    test = TestSetup( Arch_x86_64 );
  }
  ~TestInit() { test.reset(); }
};
BOOST_GLOBAL_FIXTURE( TestInit );

namespace
{
  /** Block size of the string space: STRINGSPACE_BLOCK + 1 (libsolv/src/strpool.c). */
  constexpr unsigned BLOCK = 65536;

  /** libsolv pool shared by all IdStrings. */
  ::Pool * cpool()
  { return sat::Pool::instance().get(); }

  /** Bytes used in the string space; the next new string is appended here. */
  unsigned sstrings()
  { return unsigned(cpool()->ss.sstrings); }

  /** Add new unique strings to the pool until (sstrings % BLOCK) == target_r.
   *
   * Each pad string is sized to fill the remaining gap exactly. A string of
   * length L occupies L+1 bytes (terminating '\0'). If the gap is too small
   * for a unique pad string, we overshoot into the next block and fill that
   * one up in the next round.
   */
  void padStringSpaceTo( unsigned target_r )
  {
    static unsigned cnt = 0;	// keeps pad strings unique across test cases
    for (;;)
    {
      unsigned gap = ( target_r + BLOCK - sstrings() % BLOCK ) % BLOCK;
      if ( ! gap )
        break;
      std::string pad { "bsc1290573-pad-" + std::to_string( cnt++ ) + "-" };
      std::string::size_type len = gap - 1;
      if ( len < pad.size() )
        len = 1000;	// overshoot; next round wraps into the following block
      pad.resize( len, 'x' );
      unsigned before = sstrings();
      IdString id( pad );
      // If the string had already been in the pool, nothing was appended
      // and the padding math would be wrong:
      BOOST_REQUIRE_EQUAL( sstrings(), before + len + 1 );
      BOOST_REQUIRE_EQUAL( id.asString(), pad );
    }
  }

  /** Pad the pool so that after "<kind>:<name>" was added, appending "<name>"
   * crosses a block boundary and makes libsolv realloc the string space.
   *
   * The code under test first adds the whole "<kind>:<name>" (new string,
   * appended at sstrings) and then the "<name>" suffix pointing into it.
   */
  void prepareStringSpace( const std::string & kindprefixed_r )
  {
    // After adding kindprefixed_r we want sstrings % BLOCK == BLOCK-2,
    // so that appending any name with length >= 2 needs a realloc.
    padStringSpaceTo( ( 2*BLOCK - 2 - ( kindprefixed_r.size() + 1 ) ) % BLOCK );
  }

  /** Check the realloc condition really happened during the call.
   *
   * If anything else had been added to the pool between padding and the
   * call, the test would silently miss the boundary and pass for the wrong
   * reason. So we verify both: "<kind>:<name>" ended exactly 2 bytes before
   * the boundary, and the string space now reaches into the next block.
   */
  void checkCrossedBlock( unsigned before_r, const std::string & kindprefixed_r )
  {
    unsigned afterIdent = before_r + kindprefixed_r.size() + 1;
    BOOST_REQUIRE_EQUAL( afterIdent % BLOCK, BLOCK - 2 );
    BOOST_REQUIRE_GT( sstrings() / BLOCK, ( afterIdent - 1 ) / BLOCK );
  }
}

// Direct test of the faulty code: an explicit kind prefix and a name which
// is not yet in the pool.
BOOST_AUTO_TEST_CASE(splitident_explicit_kind_new_name)
{
  const std::string name { "bsc1290573-split" };	// must be new to the pool
  const std::string ident { "pattern:" + name };

  prepareStringSpace( ident );
  unsigned before = sstrings();
  const char * oldspace = cpool()->ss.stringspace;

  // Without the fix: invalid read here, reported by valgrind.
  sat::Solvable::SplitIdent split( ident.c_str() );

  // Informational only: glibc may grow the buffer in place (no bug visible).
  std::cout << "stringspace " << (oldspace == cpool()->ss.stringspace ? "NOT moved" : "moved") << std::endl;
  checkCrossedBlock( before, ident );
  BOOST_CHECK_EQUAL( split.kind(), ResKind::pattern );
  BOOST_CHECK_EQUAL( split.name().asString(), name );
  BOOST_CHECK_EQUAL( split.ident().asString(), ident );
}

// Same problem for IdString( const char *, unsigned ), which takes a separate
// code path in IdString.cc (also used by the std::string and string_ref ctors).
// Locale.cc does this to strip trailing garbage: IdString( code_r.c_str(), sep ).
// The prefix does not end at the '\0' of the source string, which also checks
// the explicit length is honored when the argument is copied.
BOOST_AUTO_TEST_CASE(idstring_pooled_prefix_with_length)
{
  const std::string prefix { "bsc1290573-strn" };	// must be new to the pool
  const std::string full { prefix + "-suffix" };

  prepareStringSpace( full );
  unsigned before = sstrings();
  const char * oldspace = cpool()->ss.stringspace;

  // Add the full string, then create the prefix from a pointer into the pool.
  IdString fullid( full );
  // Without the fix: invalid read here, reported by valgrind.
  IdString prefixid( fullid.c_str(), prefix.size() );

  // Informational only: glibc may grow the buffer in place (no bug visible).
  std::cout << "stringspace " << (oldspace == cpool()->ss.stringspace ? "NOT moved" : "moved") << std::endl;
  checkCrossedBlock( before, full );
  BOOST_CHECK_EQUAL( fullid.asString(), full );
  BOOST_CHECK_EQUAL( prefixid.asString(), prefix );
}

// The path from the bug report: zypper/src/PackageArgs.cc prepends the kind
// for `zypper in -t pattern sap-nw` and calls
// Capability::guessPackageSpec( "pattern:sap-nw" ), which ends up in
// SplitIdent via the Capability parser (Capability.cc relFromStr).
BOOST_AUTO_TEST_CASE(guessPackageSpec_zypper_in_t_pattern)
{
  const std::string name { "bsc1290573-guess" };	// must be new to the pool
  const std::string ident { "pattern:" + name };

  // The Capability parser creates some IdStrings in function local statics
  // on first use. Trigger them now, otherwise they would be added to the
  // pool after padding and shift the string space off the boundary.
  Capability::guessPackageSpec( "pattern:bsc1290573-warmup" );

  prepareStringSpace( ident );
  unsigned before = sstrings();
  const char * oldspace = cpool()->ss.stringspace;

  // Without the fix: invalid read here, reported by valgrind.
  bool rewrote = false;
  Capability cap { Capability::guessPackageSpec( ident, rewrote ) };

  // Informational only: glibc may grow the buffer in place (no bug visible).
  std::cout << "stringspace " << (oldspace == cpool()->ss.stringspace ? "NOT moved" : "moved") << std::endl;
  checkCrossedBlock( before, ident );
  // The name contains a '-', so guessPackageSpec tries "name=edition" variants
  // too. None matches a package (empty pool), so the spec stays unchanged.
  BOOST_CHECK( ! rewrote );
  BOOST_CHECK_EQUAL( cap.asString(), ident );
}
