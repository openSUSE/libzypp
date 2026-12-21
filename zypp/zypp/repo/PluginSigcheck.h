/*---------------------------------------------------------------------\
|                          ____ _   __ __ ___                          |
|                         |__  / \ / / . \ . \                         |
|                           / / \ V /|  _/  _/                         |
|                          / /__ | | | | | |                           |
|                         /_____||_| |_| |_|                           |
|                                                                      |
\---------------------------------------------------------------------*/
/** \file	zypp/repo/PluginSigcheck.h
 */
#ifndef ZYPP_REPO_PLUGINSIGCHECK_H
#define ZYPP_REPO_PLUGINSIGCHECK_H

#include <iosfwd>
#include <optional>
#include <string>
#include <vector>
#include <map>

#include <zypp-core/Pathname.h>
#include <zypp-core/base/PtrTypes.h>
#include <zypp-core/base/Exception.h>

namespace zypp
{
  /** \defgroup SIGCHECKPLUGIN Mandatory signature checking
   * \see \ref plugin-sigcheck
   */

  ///////////////////////////////////////////////////////////////////

  /** Exception thrown by \ref SigcheckPlugins.
   * \ingroup SIGCHECKPLUGIN
   */
  struct SigcheckPluginException : public Exception
  {
    SigcheckPluginException( const Exception & history_r )
    : Exception( "SigcheckPlugin:", history_r )
    {}
    SigcheckPluginException( const std::string & msg_r )
    : Exception( "SigcheckPlugin: "+msg_r )
    {}
    SigcheckPluginException( const std::string & msg_r, const Exception & history_r )
    : Exception( "SigcheckPlugin: "+msg_r, history_r )
    {}
  };

  ///////////////////////////////////////////////////////////////////

  /**
   * \ingroup SIGCHECKPLUGIN
   */
  class SigcheckPlugin
  {
  public:
    SigcheckPlugin( const SigcheckPlugin & )                 = delete;
    SigcheckPlugin & operator=( const SigcheckPlugin & )     = delete;
    SigcheckPlugin( SigcheckPlugin && ) noexcept             = default;
    SigcheckPlugin & operator=( SigcheckPlugin && ) noexcept = default;
    ~SigcheckPlugin()                                        = default;

  public:
    using Args = std::vector<std::string>;

    /** Creates a SigcheckPlugin for \a script_r, executed chrooted to \a root_r.
     * \a script_r is the path inside \a root_r (not root prefixed).
     */
    SigcheckPlugin( Pathname root_r, Pathname script_r, Args args_r = Args() );

    /** Launch the plugin (chrooted to the root passed to the ctor).
     * \throws SigcheckPluginException on error or if already launched
     */
    void launch();

    /** Extension of a signature file to retrieve */
    std::string sigExtension() const;

    /** Extension of a key file to retrieve */
    std::string keyExtension() const;

    /** Let plugin do the signature check
     * \throws SigcheckPluginException on error
     *
     * \note If the plugin was launched chrooted, an existing root prefix
     * is stripped from the Pathname arguments.
     */
    void sigcheck( const Pathname & data_r, const Pathname & sig_r = Pathname(), const Pathname & key_r = Pathname() ) const;

  public:
    struct Impl;
  private:
    RW_pointer<Impl> _pimpl;
    friend std::ostream & operator<<( std::ostream & str, const SigcheckPlugin & obj );
  };

  ///////////////////////////////////////////////////////////////////

  /** Handle a bunch of SigcheckPlugins.
   *
   * \note: The class asserts the address of the contained SigcheckPlugins
   * does not change throughout its lifetime. It's suitable for workflows
   * to capture the address of an included \ref SigcheckPlugin.
   *
   * \ingroup SIGCHECKPLUGIN
   */
  class SigcheckPlugins
  {
  public:
    SigcheckPlugins( const SigcheckPlugins & )                 = delete;
    SigcheckPlugins & operator=( const SigcheckPlugins & )     = delete;
    SigcheckPlugins( SigcheckPlugins && ) noexcept             = default;
    SigcheckPlugins & operator=( SigcheckPlugins && ) noexcept = default;
    ~SigcheckPlugins()                                         = default;

  public:
    /** How to handle a plugin script that does not exist.
     *
     * The mode only affects scripts which do not exist (below \ref Options::root).
     * Scripts which exist but fail to launch or to verify are always an error,
     * unless the mode is \ref IgnoreMode::Always.
     *
     * Unless set explicitly in \ref Options, the mode is read from the
     * environment variable \c ZYPP_IGNORE_SIGCHECK_PLUGIN
     * (\c default, \c never, \c missing, \c always; unset means \ref IgnoreMode::Default).
     */
    enum class IgnoreMode
    {
      Default,  ///< A missing script is an error, unless the command is prefixed with '?'.
      Never,    ///< A missing script is always an error, even if the command is prefixed with '?'.
      Always,   ///< Do not use any plugin at all, missing or not.
      Missing   ///< Treat every command as if prefixed with '?'.
    };

    /** Settings for creating \ref SigcheckPlugins.
     * \code
     *   SigcheckPlugins plugins( SigcheckPlugins::Options( cmdline, plugindir ).setRoot( root ) );
     * \endcode
     */
    struct Options
    {
      /** \a cmdline_r is the \-escaped commandline, \a plugindir_r the plugin directory. */
      Options( std::string cmdline_r, Pathname plugindir_r = Pathname() )
      : cmdline { std::move(cmdline_r) }
      , plugindir { std::move(plugindir_r) }
      {}

      /** Set the root directory the plugins are executed in. */
      Options & setRoot( Pathname root_r )
      { root = std::move(root_r); return *this; }

      /** Set the \ref IgnoreMode explicitly (do not read it from the environment). */
      Options & setIgnoreMode( IgnoreMode ignoreMode_r )
      { ignoreMode = ignoreMode_r; return *this; }

      std::string               cmdline;      ///< The \-escaped commandline.
      Pathname                  plugindir;    ///< The plugin directory (not root prefixed).
      Pathname                  root { "/" }; ///< The root directory the plugins are executed in.
      std::optional<IgnoreMode> ignoreMode;   ///< Unset: read \c ZYPP_IGNORE_SIGCHECK_PLUGIN.
    };

    using Plugins = std::vector<SigcheckPlugin>;

    /** No plugins. */
    SigcheckPlugins();

    /** Setup from a \-escaped commandline.
     * Multiple commands are separated by ';'.
     * Command and arguments separated by ' '.
     * Literal '\' and separators must be \-escaped.
     * A command prefixed with '?' is skipped if its script does not exist
     * (see \ref IgnoreMode).
     *
     * The plugins are expected to be found in the \a "sigcheck/"
     * subdirectory (of \ref Options::plugindir if defined).
     *
     * Whether a script exists is checked below \ref Options::root,
     * which is also the root \ref launch runs the plugins in.
     */
    explicit SigcheckPlugins( Options options_r );

    /** Whether there are plugins defined. */
    explicit operator bool() const;

    /** All plugins (their addresses can be captured). */
    const Plugins & plugins();

    /** Launch all plugins chrooted to \ref Options::root.
     * \throws SigcheckPluginException if a plugin fails to launch
     */
    void launch();

  public:
    struct Impl;
  private:
    RW_pointer<Impl> _pimpl;
    friend std::ostream & operator<<( std::ostream & str, const SigcheckPlugins & obj );
  };

} // namespace zypp
#endif // ZYPP_REPO_PLUGINSIGCHECK_H
