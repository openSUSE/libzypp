/*---------------------------------------------------------------------\
|                          ____ _   __ __ ___                          |
|                         |__  / \ / / . \ . \                         |
|                           / / \ V /|  _/  _/                         |
|                          / /__ | | | | | |                           |
|                         /_____||_| |_| |_|                           |
|                                                                      |
\---------------------------------------------------------------------*/
/** \file	zypp/repo/PluginSigcheck.cc
 */
#include <cstdlib>
#include <iostream>
#include <vector>

#include "PluginSigcheck.h"
#include <zypp-core/base/String.h>
#include <zypp-core/base/StringV.h>
#include <zypp-core/base/LogTools.h>
#include <zypp-core/fs/PathInfo.h>
#include <zypp/PluginScript.h>

#undef  ZYPP_BASE_LOGGER_LOGGROUP
#define ZYPP_BASE_LOGGER_LOGGROUP "zypp::plugin"

namespace zypp
{
  namespace {
    using IgnoreMode = SigcheckPlugins::IgnoreMode;

    constexpr const char * ENV_IGNORE_SIGCHECK_PLUGIN = "ZYPP_IGNORE_SIGCHECK_PLUGIN";

    /** The names used in \c ZYPP_IGNORE_SIGCHECK_PLUGIN. */
    const char * asString( IgnoreMode mode_r )
    {
      switch ( mode_r ) {
        case IgnoreMode::Default: return "default";
        case IgnoreMode::Never:   return "never";
        case IgnoreMode::Always:  return "always";
        case IgnoreMode::Missing: return "missing";
      }
      return "?";
    }

    /** Read the \ref IgnoreMode from \c ZYPP_IGNORE_SIGCHECK_PLUGIN (each call, no caching). */
    IgnoreMode ignoreModeFromEnv()
    {
      const char * env = ::getenv( ENV_IGNORE_SIGCHECK_PLUGIN );
      if ( not env )
        return IgnoreMode::Default;

      const std::string val { str::trim( str::toLower( env ) ) };
      if ( val.empty() )
        return IgnoreMode::Default;
      for ( IgnoreMode mode : { IgnoreMode::Default, IgnoreMode::Never, IgnoreMode::Always, IgnoreMode::Missing } ) {
        if ( val == asString( mode ) )
          return mode;
      }
      WAR << "Ignoring unknown value " << ENV_IGNORE_SIGCHECK_PLUGIN << "='" << env << "', using '" << asString( IgnoreMode::Default ) << "'" << std::endl;
      return IgnoreMode::Default;
    }

    struct ProtocolError : SigcheckPluginException {
      ProtocolError( const PluginScript & script_r, const PluginFrame & got_r, std::string_view expected_r )
      : SigcheckPluginException(str::sprint( script_r.script(),"protocol error: got",got_r.command(),"expected",expected_r ))
      {
        if ( got_r.isErrorCommand() && not got_r.body().empty() ) {
          // An artifical limit for the exception history:
          static constexpr size_t maxErrorMessageSize = 2048;
          addHistory( got_r.body().asString( maxErrorMessageSize ) );
        }
      }
    };
  } // namespace

  /**
   * \ingroup SIGCHECKPLUGIN
   */
  struct SigcheckPlugin::Impl
  {
    Impl( Pathname root_r, Pathname script_r, Args args_r )
    : _root( std::move(root_r) )
    , _script( std::move(script_r), std::move(args_r) )
    {}

    void launch()
    {
      if ( _script.isOpen() )
        ZYPP_THROW( SigcheckPluginException(str::sprint( _script.script(),"already launched" )) );

      try {
        _script.openChrooted( _root );
        {
          // -> PLUGINBEGIN
          PluginFrame frame( "PLUGINBEGIN", { {"version","0"} } );
          _script.send( frame );
          PluginFrame ret = _script.receive();
          pDBG( dump(ret) );

          // <- PLUGINSETUP (optional)
          if ( not ret.isAckCommand() ) {
            // Optional PLUGINSETUP
            if ( ret.command() != "PLUGINSETUP" ) {
              ZYPP_THROW( ProtocolError( _script, ret, "PLUGINSETUP" ) );
            }
            if ( ret.hasKey( "sig_extension" ) )
              _sigExtension = ret.getHeader( "sig_extension" );
            if ( ret.hasKey( "key_extension" ) )
              _keyExtension = ret.getHeader( "key_extension" );
          }
        }
      }
      catch( const zypp::Exception & e ) {
        _script.close();
        ZYPP_THROW( SigcheckPluginException(str::sprint( "failed to launch",_script.script() ), e ) );
      }
    }

    void sigcheck( const Pathname & data_r, const Pathname & sig_r = Pathname(), const Pathname & key_r = Pathname() ) const
    {
      if ( not _script.isOpen() )
        ZYPP_THROW( SigcheckPluginException(str::sprint( _script.script(),"not launched" )) );

      const Pathname & root { _script.getChroot() };
      auto sanitizePath = [&root] ( const Pathname & path_r ) -> Pathname {
        return Pathname::stripprefix( root, path_r );
      };

      try {
        // -> SIGCHECK
        PluginFrame frame( "SIGCHECK" );
        frame.addHeader( "data", sanitizePath( data_r ).asString() );
        if ( not sig_r.empty() )
          frame.addHeader( "sig", sanitizePath( sig_r ).asString() );
        if ( not key_r.empty() )
          frame.addHeader( "key", sanitizePath( key_r ).asString() );

        _script.send( frame );
        PluginFrame ret = _script.receive();
        pDBG( dump(ret) );

        if ( not ret.isAckCommand() ) {
          ZYPP_THROW( ProtocolError( _script, ret, "ACK" ) );
        }
      }
      catch( const zypp::Exception & e ) {
        ZYPP_THROW( SigcheckPluginException(str::sprint( _script.script(),"FAILED" ), e ) );
      }
    }

    Pathname _root;   ///< The root the script is executed in.
    PluginScript _script;
    std::string _sigExtension;
    std::string _keyExtension;
  };

  std::ostream & operator<<( std::ostream & str, const SigcheckPlugin::Impl & obj )
  { return str << obj._script; }

  ///////////////////////////////////////////////////////////////////

  SigcheckPlugin::SigcheckPlugin( Pathname root_r, Pathname script_r, Args args_r )
  : _pimpl { new Impl( std::move(root_r), std::move(script_r), std::move(args_r) ) }
  {}

  void SigcheckPlugin::launch()
  { return _pimpl->launch(); }

  std::string SigcheckPlugin::sigExtension() const
  { return _pimpl->_sigExtension; }

  std::string SigcheckPlugin::keyExtension() const
  { return _pimpl->_keyExtension; }

  void SigcheckPlugin::sigcheck( const Pathname & data_r, const Pathname & sig_r, const Pathname & key_r ) const
  { return _pimpl->sigcheck( data_r, sig_r, key_r ); }

  std::ostream & operator<<( std::ostream & str, const SigcheckPlugin & obj )
  { return str << *obj._pimpl; }

  ///////////////////////////////////////////////////////////////////

  struct SigcheckPlugins::Impl
  {
    Impl()
    {}

    Impl( Options options_r )
    {
      const Pathname & root { options_r.root };
      const IgnoreMode ignoreMode { options_r.ignoreMode ? *options_r.ignoreMode : ignoreModeFromEnv() };
      if ( ignoreMode == IgnoreMode::Always ) {
        WAR << "Not using any sigcheck plugin '" << options_r.cmdline << "' (" << ENV_IGNORE_SIGCHECK_PLUGIN << "=" << asString( ignoreMode ) << ")" << std::endl;
        return;
      }

      for ( std::string_view cmd : strv::splitBSEscaped( options_r.cmdline, ";" ) ) {
        bool                 allowMissing = false;
        Pathname             plugpath;
        SigcheckPlugin::Args plugargs;
        for ( std::string_view arg : strv::splitBSEscaped( cmd /*blank*/ ) ) {
          if ( arg.empty() )
            continue;
          if ( plugpath.empty() ) {
            if ( arg[0] == '?' ) {
              allowMissing = true;
              arg.remove_prefix( 1 );
              if ( arg.empty() ) {
                // A bare '?' would otherwise denote the sigcheck directory itself.
                WAR << "Ignoring sigcheck plugin command with empty name: '" << cmd << "'" << std::endl;
                break;  // plugpath stays empty: command is dropped
              }
            }
            // Prevent configured arg from escaping the sigcheck directory (bsc#1265223)
            plugpath = Pathname::assertprefix( options_r.plugindir / "sigcheck", strv::unBSEscape( arg ) );
          } else {
            plugargs.emplace_back( strv::unBSEscape( arg ) );
          }
        }

        if ( not plugpath.empty() ) {
          // A missing script which must not be skipped is kept, so launch() reports the error.
          // (IgnoreMode::Always returned early above.)
          const bool skipMissing = ( ignoreMode == IgnoreMode::Missing ) || ( ignoreMode == IgnoreMode::Default && allowMissing );
          if ( skipMissing && not PathInfo( Pathname::assertprefix( root, plugpath ) ).isExist() ) {
            const std::string reason { ignoreMode == IgnoreMode::Missing ? str::sconcat( ENV_IGNORE_SIGCHECK_PLUGIN, "=", asString( ignoreMode ) )
                                                                         : std::string( "optional '?'" ) };
            WAR << "Skipping missing sigcheck plugin " << Pathname::showRootIf( root, plugpath ) << " (" << reason << ")" << std::endl;
            continue;
          }
          _plugins.emplace_back( root, std::move(plugpath), std::move(plugargs) );
        }
      }
    }

    explicit operator bool() const
    { return not _plugins.empty();   }

    void launch()
    { for ( auto & plugin : _plugins ) plugin.launch(); }

    Plugins _plugins; ///< \note Assert the vector is never reallocated!
  };

  std::ostream & operator<<( std::ostream & str, const SigcheckPlugins::Impl & obj )
  { return str << obj._plugins; }

  ///////////////////////////////////////////////////////////////////

  SigcheckPlugins::SigcheckPlugins()
  : _pimpl { new Impl() }
  {}

  SigcheckPlugins::SigcheckPlugins( Options options_r )
  : _pimpl { new Impl( std::move(options_r) ) }
  {}

  SigcheckPlugins::operator bool() const
  { return bool(*_pimpl); }

  const SigcheckPlugins::Plugins & SigcheckPlugins::plugins()
  { return _pimpl->_plugins; }

  void SigcheckPlugins::launch()
  { return _pimpl->launch(); }

  std::ostream & operator<<( std::ostream & str, const SigcheckPlugins & obj )
  { return str << *obj._pimpl; }

} // namespace zypp
