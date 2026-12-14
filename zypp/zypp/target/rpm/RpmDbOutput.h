/*---------------------------------------------------------------------\
|                          ____ _   __ __ ___                          |
|                         |__  / \ / / . \ . \                         |
|                           / / \ V /|  _/  _/                         |
|                          / /__ | | | | | |                           |
|                         /_____||_| |_| |_|                           |
|                                                                      |
\---------------------------------------------------------------------*/
#ifndef ZYPP_TARGET_RPM_RPMDBOUTPUT_H
#define ZYPP_TARGET_RPM_RPMDBOUTPUT_H

#include <string>

#include <zypp-core/base/Regex.h>
#include <zypp-core/base/String.h>

namespace zypp
{
  namespace target
  {
    namespace rpm
    {
      namespace detail
      {
        /** Filter rpm --runposttrans output and identify script boundaries. */
        class RunPosttransOutputParser
        {
        public:
          enum class Result { ignore, scriptStart, nonVerboseScriptStart, output };

          Result process( const std::string & line_r, std::string & output_r )
          {
            output_r.clear();

            if ( str::startsWith( line_r, "D:" ) ) {
              if ( str::regex_match( line_r, _what, _scriptStartRx ) ) {
                output_r = "RIPOFF:" + _what[1];
                _silent = false;
                return Result::scriptStart;
              }
              return Result::ignore;
            }

            if ( str::regex_match( line_r, _what, _runningRx ) ) {
              output_r = _what[1];
              return Result::nonVerboseScriptStart;
            }

            if ( _silent || str::startsWith( line_r, "+ " ) )
              return Result::ignore;

            output_r = line_r;
            return Result::output;
          }

        private:
          static const str::regex _scriptStartRx;
          static const str::regex _runningRx;
          str::smatch _what;
          bool _silent = true;
        };

        inline const str::regex RunPosttransOutputParser::_scriptStartRx {
          "^D: (%.*): (scriptlet start|running .* scriptlet\\.?)$"
        };
        inline const str::regex RunPosttransOutputParser::_runningRx {
          "^Running (%[^)]*[)])$"
        };
      }
    }
  }
}

#endif // ZYPP_TARGET_RPM_RPMDBOUTPUT_H
