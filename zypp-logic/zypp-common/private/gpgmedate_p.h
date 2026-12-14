/*---------------------------------------------------------------------\
|                          ____ _   __ __ ___                          |
|                         |__  / \ / / . \ . \                         |
|                           / / \ V /|  _/  _/                         |
|                          / /__ | | | | | |                           |
|                         /_____||_| |_| |_|                           |
|                                                                      |
\---------------------------------------------------------------------*/
/** \file	zypp-common/private/gpgmedate_p.h
 *
*/
#ifndef ZYPP_PRIVATE_GPGMEDATE_H
#define ZYPP_PRIVATE_GPGMEDATE_H

#include <limits>
#include <type_traits>

#include <zypp-core/Date.h>

namespace zypp
{
  namespace detail
  {
    /** Convert a timestamp read from gpgme into a \ref Date.
     *
     * gpgme declares these timestamps as long int (1.24 and older) or
     * unsigned long int (2.x) and uses -1 for an invalid one. On a 32-bit
     * time_t dates after 2038 do not fit, clamp them instead of letting
     * them wrap.
     *
     * The invalid -1 is preserved: Date(-1) can be formatted, while
     * Date::ValueType::max() can not.
     */
    template <typename Tp>
    Date gpgmeDate( Tp val_r )
    {
      if constexpr ( std::is_signed_v<Tp> ) {
        if ( val_r < 0 )
          return Date( -1 );
      }
      else {
        if ( val_r == static_cast<Tp>( -1 ) )
          return Date( -1 );
      }

      constexpr auto max = std::numeric_limits<Date::ValueType>::max();
      if ( static_cast<unsigned long long>( val_r ) > static_cast<unsigned long long>( max ) )
        return Date( max );
      return Date( val_r );
    }
  } // namespace detail
} // namespace zypp

#endif
