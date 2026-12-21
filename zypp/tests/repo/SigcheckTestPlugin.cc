/** \file SigcheckTestPlugin.cc
 * A sigcheck plugin for \c PluginSigcheck_test.
 *
 * Usage: sigcheck-testplugin LOGFILE BEHAVIOUR
 *
 * Every frame received is appended to LOGFILE (absolute path).
 * BEHAVIOUR selects the answers:
 * \li \c ack      PLUGINBEGIN -> ACK,         SIGCHECK -> ACK
 * \li \c setup    PLUGINBEGIN -> PLUGINSETUP, SIGCHECK -> ACK
 *                 (sig_extension:.sig, key_extension:.key)
 * \li \c reject   PLUGINBEGIN -> ACK,         SIGCHECK -> ERROR "rejected by sigcheck-testplugin"
 * \li \c badbegin PLUGINBEGIN -> BOGUS
 * \li \c exit     exit(1) after PLUGINBEGIN, without an answer
 *
 * _DISCONNECT is always answered with ACK and ends the plugin.
 */
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <string>

#include <zypp-core/rpc/PluginFrame.h>

using zypp::PluginFrame;

namespace
{
  void answer( const PluginFrame & frame_r )
  {
    frame_r.writeTo( std::cout );
    std::cout.flush();
  }
}

int main( int argc, char * argv[] )
{
  if ( argc != 3 ) {
    std::cerr << "Usage: " << argv[0] << " LOGFILE BEHAVIOUR" << std::endl;
    return 2;
  }
  std::ofstream log { argv[1], std::ios::app };
  const std::string behaviour { argv[2] };

  try {
    while ( std::cin.peek() != EOF ) {
      const PluginFrame frame { std::cin };
      frame.writeTo( log );
      log.flush();

      const std::string & cmd { frame.command() };
      if ( cmd == "_DISCONNECT" ) {
        answer( PluginFrame( PluginFrame::ackCommand() ) );
        return 0;
      }
      else if ( cmd == "PLUGINBEGIN" ) {
        if ( behaviour == "exit" )
          return 1;
        else if ( behaviour == "badbegin" )
          answer( PluginFrame( "BOGUS" ) );
        else if ( behaviour == "setup" )
          answer( PluginFrame( "PLUGINSETUP", { { "sig_extension", ".sig" }, { "key_extension", ".key" } } ) );
        else
          answer( PluginFrame( PluginFrame::ackCommand() ) );
      }
      else if ( cmd == "SIGCHECK" ) {
        if ( behaviour == "reject" )
          answer( PluginFrame( PluginFrame::errorCommand(), std::string( "rejected by sigcheck-testplugin" ) ) );
        else
          answer( PluginFrame( PluginFrame::ackCommand() ) );
      }
      else {
        answer( PluginFrame( PluginFrame::enomethodCommand() ) );
      }
    }
  }
  catch ( const std::exception & e ) {
    std::cerr << argv[0] << ": " << e.what() << std::endl;
    return 3;
  }
  return 0;
}
