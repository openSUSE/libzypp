#include <cstdlib>

#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

#include <zypp-core/base/LogTools.h>
#include <zypp-core/base/StringV.h>
#include <zypp-core/rpc/PluginFrame.h>
#include <zypp/PathInfo.h>
#include <zypp/TmpPath.h>
#include <zypp/PluginScript.h>
#include <zypp/repo/PluginSigcheck.h>

using namespace zypp;
using IgnoreMode = SigcheckPlugins::IgnoreMode;
using Names      = std::vector<std::string>;

namespace
{
  constexpr const char * ENV_IGNORE_SIGCHECK_PLUGIN = "ZYPP_IGNORE_SIGCHECK_PLUGIN";

  /** A temp directory with a fake root and a sibling directory outside of it:
   * \code
   *   <tmp>/root/plugins/sigcheck/installed   exists and is executable
   *   <tmp>/root/plugins/sigcheck/noexec      exists but is not executable
   *   <tmp>/root/plugins/sigcheck/absent      does not exist
   *   <tmp>/outside/escaped                   exists and is executable, but outside the root
   * \endcode
   * The script names are chosen to differ from the \c ZYPP_IGNORE_SIGCHECK_PLUGIN values.
   * The tests only touch files below <tmp>, never files of the host system.
   */
  struct FakeRoot
  {
    FakeRoot()
    {
      const Pathname dir { root() / plugindir() / "sigcheck" };
      BOOST_REQUIRE_EQUAL( filesystem::assert_dir( dir ), 0 );
      BOOST_REQUIRE_EQUAL( filesystem::assert_file_mode( dir / "installed", 0755 ), 0 );
      BOOST_REQUIRE_EQUAL( filesystem::assert_file_mode( dir / "noexec", 0644 ), 0 );
      BOOST_REQUIRE_EQUAL( filesystem::assert_dir( outside() ), 0 );
      BOOST_REQUIRE_EQUAL( filesystem::assert_file_mode( escaped(), 0755 ), 0 );
    }

    Pathname root() const
    { return _tmp.path() / "root"; }

    /** A directory next to the root, it does not contain any plugins. */
    Pathname outside() const
    { return _tmp.path() / "outside"; }

    /** An executable outside the root (absolute host path). */
    Pathname escaped() const
    { return outside() / "escaped"; }

    /** Not root prefixed, like \c ZConfig::pluginsPath. */
    static Pathname plugindir()
    { return "/plugins"; }

    filesystem::TmpDir _tmp;
  };

  /** Change the current directory to \a dir_r for the lifetime of the object. */
  struct ChdirGuard
  {
    ChdirGuard( const Pathname & dir_r )
    : _old { std::filesystem::current_path() }
    { std::filesystem::current_path( dir_r.asString() ); }
    ~ChdirGuard()
    { std::filesystem::current_path( _old ); }
  private:
    std::filesystem::path _old;
  };

  /** Unset \c ZYPP_IGNORE_SIGCHECK_PLUGIN (or set it to \a value_r) for the lifetime of the object. */
  struct EnvGuard
  {
    EnvGuard( const char * value_r = nullptr )
    {
      if ( value_r )
        ::setenv( ENV_IGNORE_SIGCHECK_PLUGIN, value_r, 1 );
      else
        ::unsetenv( ENV_IGNORE_SIGCHECK_PLUGIN );
    }
    ~EnvGuard()
    { ::unsetenv( ENV_IGNORE_SIGCHECK_PLUGIN ); }
  };

  /** The script paths (relative to \c plugindir/sigcheck) of the plugins which were kept. */
  Names names( SigcheckPlugins & plugins_r )
  {
    static const std::string prefix { ( FakeRoot::plugindir() / "sigcheck" ).asString() + "/" };
    Names ret;
    for ( const auto & plugin : plugins_r.plugins() ) {
      // "PluginScript[pid] /path/to/script" (not launched, so no chroot is shown)
      const std::string str { str::Str() << plugin };
      const auto pos { str.find( prefix ) };
      BOOST_REQUIRE_NE( pos, std::string::npos );
      ret.push_back( str.substr( pos + prefix.size() ) );
    }
    return ret;
  }

  /** Create the plugins below \a root_r with an explicit \a mode_r and return the kept names. */
  Names parse( const FakeRoot & root_r, const std::string & cmdline_r, IgnoreMode mode_r )
  {
    SigcheckPlugins plugins { SigcheckPlugins::Options( cmdline_r, FakeRoot::plugindir() ).setRoot( root_r.root() ).setIgnoreMode( mode_r ) };
    BOOST_CHECK_EQUAL( bool(plugins), not plugins.plugins().empty() );
    return names( plugins );
  }

  /** Create the plugins below \a root_r, reading the mode from the environment. */
  Names parseEnv( const FakeRoot & root_r, const std::string & cmdline_r )
  {
    SigcheckPlugins plugins { SigcheckPlugins::Options( cmdline_r, FakeRoot::plugindir() ).setRoot( root_r.root() ) };
    return names( plugins );
  }
} // namespace

#define CHECK_NAMES( EXPR, ... ) do { const Names got { EXPR }; const Names exp { __VA_ARGS__ }; \
                                      BOOST_CHECK_EQUAL_COLLECTIONS( got.begin(), got.end(), exp.begin(), exp.end() ); } while ( false )

/** Parsing the commandline: separators, arguments, '?' marker and escaping.
 * Plugin names are confined to the sigcheck directory (bsc#1265223).
 */
BOOST_AUTO_TEST_CASE(parser)
{
  FakeRoot root;
  CHECK_NAMES( parse( root, "", IgnoreMode::Default ) );
  CHECK_NAMES( parse( root, " ; ;", IgnoreMode::Default ) );
  CHECK_NAMES( parse( root, "installed", IgnoreMode::Default ), "installed" );
  CHECK_NAMES( parse( root, " installed arg1 arg2 ; noexec ", IgnoreMode::Default ), "installed", "noexec" );
  // must not escape the sigcheck directory (bsc#1265223)
  CHECK_NAMES( parse( root, "../../sigcheck/installed", IgnoreMode::Default ), "sigcheck/installed" );
  CHECK_NAMES( parse( root, "/abs/name", IgnoreMode::Default ), "abs/name" );
  // a bare '?' denotes no plugin; "? name" drops the whole command
  CHECK_NAMES( parse( root, "?", IgnoreMode::Default ) );
  CHECK_NAMES( parse( root, "? installed", IgnoreMode::Default ) );
  CHECK_NAMES( parse( root, "?;installed", IgnoreMode::Default ), "installed" );
  // an escaped '?' is part of the name, not the optional marker
  CHECK_NAMES( parse( root, "\\?absent", IgnoreMode::Default ), "?absent" );
  // '?' is only special in the plugin name, not in arguments
  CHECK_NAMES( parse( root, "installed ?arg", IgnoreMode::Default ), "installed" );
}

/** IgnoreMode::Default: only absent plugins marked with '?' are skipped. */
BOOST_AUTO_TEST_CASE(mode_default)
{
  FakeRoot root;
  // absent mandatory plugins are kept, so launch() reports the error
  CHECK_NAMES( parse( root, "absent", IgnoreMode::Default ), "absent" );
  CHECK_NAMES( parse( root, "?absent", IgnoreMode::Default ) );
  CHECK_NAMES( parse( root, "?installed", IgnoreMode::Default ), "installed" );
  // existing but broken plugins are never skipped
  CHECK_NAMES( parse( root, "?noexec", IgnoreMode::Default ), "noexec" );
  CHECK_NAMES( parse( root, "?absent;installed;absent", IgnoreMode::Default ), "installed", "absent" );
}

/** IgnoreMode::Never: absent plugins are kept (and fail on launch), even if marked with '?'. */
BOOST_AUTO_TEST_CASE(mode_never)
{
  FakeRoot root;
  CHECK_NAMES( parse( root, "absent", IgnoreMode::Never ), "absent" );
  CHECK_NAMES( parse( root, "?absent", IgnoreMode::Never ), "absent" );
  CHECK_NAMES( parse( root, "?installed", IgnoreMode::Never ), "installed" );
}

/** IgnoreMode::Missing: every absent plugin is skipped, existing ones are kept. */
BOOST_AUTO_TEST_CASE(mode_missing)
{
  FakeRoot root;
  CHECK_NAMES( parse( root, "absent", IgnoreMode::Missing ) );
  CHECK_NAMES( parse( root, "?absent", IgnoreMode::Missing ) );
  CHECK_NAMES( parse( root, "absent;installed;noexec", IgnoreMode::Missing ), "installed", "noexec" );
}

/** IgnoreMode::Always: no plugin is used at all, existing or not. */
BOOST_AUTO_TEST_CASE(mode_always)
{
  FakeRoot root;
  CHECK_NAMES( parse( root, "installed;?installed;absent;noexec", IgnoreMode::Always ) );
}

/** The existence check looks below Options::root, also for a relative plugindir. */
BOOST_AUTO_TEST_CASE(root)
{
  FakeRoot root;
  // The scripts exist only below the fake root, not in another root.
  SigcheckPlugins other { SigcheckPlugins::Options( "?installed", FakeRoot::plugindir() ).setRoot( root.outside() ).setIgnoreMode( IgnoreMode::Default ) };
  BOOST_CHECK( not other );
  CHECK_NAMES( parse( root, "?installed", IgnoreMode::Default ), "installed" );

  // A relative plugindir is resolved below the root (like the exec after chroot+chdir("/")),
  // it must not escape the root. (Plain root/plugindir would denote <tmp>/plugins.)
  SigcheckPlugins rel { SigcheckPlugins::Options( "?installed", "../plugins" ).setRoot( root.root() ).setIgnoreMode( IgnoreMode::Default ) };
  CHECK_NAMES( names( rel ), "installed" );
}

/** The mode is read from ZYPP_IGNORE_SIGCHECK_PLUGIN unless set explicitly in Options. */
BOOST_AUTO_TEST_CASE(env)
{
  FakeRoot root;
  {
    EnvGuard env;
    CHECK_NAMES( parseEnv( root, "absent;?absent" ), "absent" );
  }
  {
    EnvGuard env { "default" };
    CHECK_NAMES( parseEnv( root, "absent;?absent" ), "absent" );
  }
  {
    EnvGuard env { "never" };
    CHECK_NAMES( parseEnv( root, "absent;?absent" ), "absent", "absent" );
  }
  {
    EnvGuard env { " Missing " };  // trimmed and case insensitive
    CHECK_NAMES( parseEnv( root, "absent;?absent;installed" ), "installed" );
  }
  {
    EnvGuard env { "always" };
    CHECK_NAMES( parseEnv( root, "installed" ) );
    // an explicit mode wins over the environment
    CHECK_NAMES( parse( root, "installed", IgnoreMode::Default ), "installed" );
  }
  {
    EnvGuard env { "bogus" };    // unknown values act as default
    CHECK_NAMES( parseEnv( root, "absent;?absent" ), "absent" );
  }
}

/** PluginScript::open() checks the script below the chroot, and a script path can not escape it. */
BOOST_AUTO_TEST_CASE(pluginscript_chroot_check)
{
  FakeRoot root;
  BOOST_REQUIRE( PathInfo( root.escaped() ).isX() );  // precondition: an unclamped check would find it

  // An absolute script which exists outside, but not below the root.
  {
    PluginScript scr;
    try {
      scr.open( root.escaped(), root.root() );
      BOOST_ERROR( "open() must fail for a script absent below the chroot" );
    }
    catch ( const PluginScriptException & e ) {
      BOOST_CHECK_NE( e.msg().find( "not executable" ), std::string::npos );
    }
  }
  // A relative script must not escape the chroot. Unclamped, it would be checked as
  // <root>/../outside/escaped (relative to the current directory, set to the root here).
  {
    ChdirGuard cwd { root.root() };
    PluginScript scr;
    try {
      scr.open( "../outside/escaped", root.root() );
      BOOST_ERROR( "open() must fail for a relative script escaping the chroot" );
    }
    catch ( const PluginScriptException & e ) {
      BOOST_CHECK_NE( e.msg().find( "not executable" ), std::string::npos );
    }
  }
  // The script exists below the fake root: the existence check must pass. Exec may still
  // fail (chroot needs privileges, there is no /bin/sh in the fake root), but not because
  // of the check.
  {
    PluginScript scr;
    try {
      scr.open( FakeRoot::plugindir() / "sigcheck/installed", root.root() );
      scr.close();
    }
    catch ( const PluginScriptException & e ) {
      BOOST_CHECK_EQUAL( e.msg().find( "not executable" ), std::string::npos );
    }
  }
}

///////////////////////////////////////////////////////////////////
// Running the plugin (sigcheck-testplugin, see SigcheckTestPlugin.cc).
//
// The plugin runs with root "/" (no chroot, which would need UID 0).
///////////////////////////////////////////////////////////////////
namespace
{
  struct PluginTimeout
  {
    PluginTimeout() { PluginScript::defaultTimeout( 3 ); }  // a broken plugin must not hang the test
  };

  /** A temp dir for the plugin's log and the files to check. */
  struct PluginRun
  {
    PluginRun()
    { BOOST_REQUIRE( PathInfo( SIGCHECK_TESTPLUGIN ).isX() ); }

    /** A plugin running \a behaviour_r (see SigcheckTestPlugin.cc). */
    SigcheckPlugin plugin( const std::string & behaviour_r ) const
    { return SigcheckPlugin( "/", SIGCHECK_TESTPLUGIN, { log().asString(), behaviour_r } ); }

    Pathname log() const  { return _tmp.path() / "log"; }
    Pathname data() const { return _tmp.path() / "repomd.xml"; }
    Pathname sig() const  { return _tmp.path() / "repomd.xml.sig"; }
    Pathname key() const  { return _tmp.path() / "repomd.xml.key"; }

    /** The frames the plugin received so far. */
    std::vector<PluginFrame> received() const
    {
      std::vector<PluginFrame> ret;
      std::ifstream in { log().asString() };
      while ( in && in.peek() != EOF )
        ret.emplace_back( in );
      return ret;
    }

    filesystem::TmpDir _tmp;
  };

  /** The message and history of the exception thrown by \a fnc_r, or empty if nothing was thrown. */
  template <class Fnc>
  std::string thrown( Fnc && fnc_r )
  {
    try {
      fnc_r();
    }
    catch ( const SigcheckPluginException & e ) {
      return e.asString() + "\n" + e.historyAsString();
    }
    return std::string();
  }

  bool contains( const std::string & str_r, const std::string & sub_r )
  { return str_r.find( sub_r ) != std::string::npos; }
} // namespace

BOOST_GLOBAL_FIXTURE( PluginTimeout );

/** A plugin answering ACK: no extra files, SIGCHECK passes, the expected frames are sent. */
BOOST_AUTO_TEST_CASE(plugin_ack)
{
  PluginRun run;
  {
    SigcheckPlugin plugin { run.plugin( "ack" ) };
    plugin.launch();
    BOOST_CHECK_EQUAL( plugin.sigExtension(), "" );
    BOOST_CHECK_EQUAL( plugin.keyExtension(), "" );
    BOOST_CHECK_EQUAL( thrown( [&]{ plugin.sigcheck( run.data() ); } ), "" );
  } // dtor sends _DISCONNECT

  const auto frames { run.received() };
  BOOST_REQUIRE_EQUAL( frames.size(), 3u );
  BOOST_CHECK_EQUAL( frames[0].command(), "PLUGINBEGIN" );
  BOOST_CHECK_EQUAL( frames[0].getHeaderNT( "version" ), "0" );
  BOOST_CHECK_EQUAL( frames[1].command(), "SIGCHECK" );
  BOOST_CHECK_EQUAL( frames[1].getHeaderNT( "data" ), run.data().asString() );
  BOOST_CHECK( not frames[1].hasKey( "sig" ) );
  BOOST_CHECK( not frames[1].hasKey( "key" ) );
  BOOST_CHECK_EQUAL( frames[2].command(), "_DISCONNECT" );
}

/** A plugin answering PLUGINSETUP: sig/key extensions are used, SIGCHECK sends all 3 paths. */
BOOST_AUTO_TEST_CASE(plugin_setup)
{
  PluginRun run;
  {
    SigcheckPlugin plugin { run.plugin( "setup" ) };
    plugin.launch();
    BOOST_CHECK_EQUAL( plugin.sigExtension(), ".sig" );
    BOOST_CHECK_EQUAL( plugin.keyExtension(), ".key" );
    BOOST_CHECK_EQUAL( thrown( [&]{ plugin.sigcheck( run.data(), run.sig(), run.key() ); } ), "" );
  }

  const auto frames { run.received() };
  BOOST_REQUIRE_EQUAL( frames.size(), 3u );
  BOOST_CHECK_EQUAL( frames[1].command(), "SIGCHECK" );
  BOOST_CHECK_EQUAL( frames[1].getHeaderNT( "data" ), run.data().asString() );
  BOOST_CHECK_EQUAL( frames[1].getHeaderNT( "sig" ), run.sig().asString() );
  BOOST_CHECK_EQUAL( frames[1].getHeaderNT( "key" ), run.key().asString() );
}

/** A plugin rejecting the data: sigcheck() throws, the plugin's message is in the history. */
BOOST_AUTO_TEST_CASE(plugin_reject)
{
  PluginRun run;
  SigcheckPlugin plugin { run.plugin( "reject" ) };
  plugin.launch();
  const std::string err { thrown( [&]{ plugin.sigcheck( run.data() ); } ) };
  BOOST_CHECK( contains( err, "FAILED" ) );
  BOOST_CHECK( contains( err, "rejected by sigcheck-testplugin" ) );  // the ERROR body is in the history
}

/** launch() fails for a wrong answer to PLUGINBEGIN and for a plugin which exits early. */
BOOST_AUTO_TEST_CASE(plugin_launch_errors)
{
  PluginRun run;
  {
    SigcheckPlugin plugin { run.plugin( "badbegin" ) };
    const std::string err { thrown( [&]{ plugin.launch(); } ) };
    BOOST_CHECK( contains( err, "failed to launch" ) );
    BOOST_CHECK( contains( err, "BOGUS" ) );      // protocol error: got BOGUS expected PLUGINSETUP
  }
  {
    SigcheckPlugin plugin { run.plugin( "exit" ) };
    BOOST_CHECK( contains( thrown( [&]{ plugin.launch(); } ), "failed to launch" ) );
  }
}

/** sigcheck() needs a launched plugin, launch() must not be called twice. */
BOOST_AUTO_TEST_CASE(plugin_state)
{
  PluginRun run;
  SigcheckPlugin plugin { run.plugin( "ack" ) };
  BOOST_CHECK( contains( thrown( [&]{ plugin.sigcheck( run.data() ); } ), "not launched" ) );
  plugin.launch();
  BOOST_CHECK( contains( thrown( [&]{ plugin.launch(); } ), "already launched" ) );
  BOOST_CHECK_EQUAL( thrown( [&]{ plugin.sigcheck( run.data() ); } ), "" );
}

/** The whole way through SigcheckPlugins: plugin dir, a skipped '?' plugin,
 * arguments (with an escaped blank), launch() and sigcheck().
 */
BOOST_AUTO_TEST_CASE(plugins_cmdline)
{
  PluginRun run;
  const Pathname plugindir { run._tmp.path() / "plugins" };
  BOOST_REQUIRE_EQUAL( filesystem::assert_dir( plugindir / "sigcheck" ), 0 );
  BOOST_REQUIRE_EQUAL( filesystem::symlink( SIGCHECK_TESTPLUGIN, plugindir / "sigcheck/testplugin" ), 0 );

  const std::string cmdline { str::sconcat( "?absent;testplugin ", strv::doBSEscape( run.log().asString(), " ;" ), " setup" ) };
  SigcheckPlugins plugins { SigcheckPlugins::Options( cmdline, plugindir ).setIgnoreMode( IgnoreMode::Default ) };
  BOOST_REQUIRE_EQUAL( plugins.plugins().size(), 1u );
  BOOST_CHECK_EQUAL( thrown( [&]{ plugins.launch(); } ), "" );

  const SigcheckPlugin & plugin { plugins.plugins().front() };
  BOOST_CHECK_EQUAL( plugin.sigExtension(), ".sig" );
  BOOST_CHECK_EQUAL( thrown( [&]{ plugin.sigcheck( run.data(), run.sig() ); } ), "" );
}
