/*---------------------------------------------------------------------\
|                          ____ _   __ __ ___                          |
|                         |__  / \ / / . \ . \                         |
|                           / / \ V /|  _/  _/                         |
|                          / /__ | | | | | |                           |
|                         /_____||_| |_| |_|                           |
|                                                                      |
\---------------------------------------------------------------------*/
/** \file	zypp/sat/IdString.cc
 *
*/
#include <iostream>
#include <cstdint>
#include <string>
#include <boost/mpl/int.hpp>
#include <boost/utility/string_ref.hpp>

#include <zypp/IdString.h>
#include <zypp/ng/sat/stringpool.h>

using std::endl;

///////////////////////////////////////////////////////////////////
namespace zypp
{ /////////////////////////////////////////////////////////////////

  const IdString IdString::Null ( sat::detail::noId );
  const IdString IdString::Empty( sat::detail::emptyId );

  using zyppng::sat::StringPool;

  namespace
  {
    /** Whether \a str_r points into the pools own string space. */
    inline bool inStringSpace( const sat::detail::CPool * pool_r, const char * str_r )
    {
      std::uintptr_t beg = reinterpret_cast<std::uintptr_t>( pool_r->ss.stringspace );
      std::uintptr_t ptr = reinterpret_cast<std::uintptr_t>( str_r );
      return beg && ptr >= beg && ptr < beg + pool_r->ss.sstrings;
    }

    // bsc#1290573: libsolv may realloc its string space while looking up or
    // appending a string. If the argument points into the string space (e.g.
    // a substring of some IdString::c_str()), it would dangle before libsolv
    // is done with it. Such strings are copied before they are passed to the pool.

    inline sat::detail::IdType str2id( const char * str_r )
    {
      sat::detail::CPool * pool { StringPool::instance().getPool() };
      if ( str_r && inStringSpace( pool, str_r ) )
        return ::pool_str2id( pool, std::string( str_r ).c_str(), /*create*/true );
      return ::pool_str2id( pool, str_r, /*create*/true );
    }

    inline sat::detail::IdType strn2id( const char * str_r, unsigned len_r )
    {
      sat::detail::CPool * pool { StringPool::instance().getPool() };
      if ( str_r && inStringSpace( pool, str_r ) )
        return ::pool_strn2id( pool, std::string( str_r, len_r ).c_str(), len_r, /*create*/true );
      return ::pool_strn2id( pool, str_r, len_r, /*create*/true );
    }
  } // namespace

  /////////////////////////////////////////////////////////////////

  IdString::IdString( const char * str_r )
  : _id( str2id( str_r ) )
  {}

  IdString::IdString( const char * str_r, unsigned len_r )
  : _id( strn2id( str_r, len_r ) )
  {}

  IdString::IdString( const std::string & str_r )
  : IdString( str_r.c_str(), str_r.length() )
  {}

  IdString::IdString( boost::string_ref str_r )
  : IdString( str_r.data(), str_r.length() )
  {}

  unsigned IdString::size() const
  { return ::strlen( c_str() ); }

  const char * IdString::c_str() const
  { return _id ? ::pool_id2str( StringPool::instance().getPool(), _id ) : ""; }

  int IdString::compare( const IdString & rhs ) const
  {
    if ( _id == rhs._id )
      return 0;
    // Explicitly handle IdString::Null < ""
    if ( ! _id )
      return -1;
    if ( ! rhs._id )
      return 1;
    return ::strcmp( c_str(), rhs.c_str() );
  }

  int IdString::compare( const char * rhs ) const
  {
    // Explicitly handle IdString::Null == (const char *)0
    if ( ! _id )
      return rhs ? -1 : 0;
    if ( ! rhs )
      return _id ? 1 : 0;
    return ::strcmp( c_str(), rhs );
  }

  /******************************************************************
  **
  **	FUNCTION NAME : operator<<
  **	FUNCTION TYPE : std::ostream &
  */
  std::ostream & operator<<( std::ostream & str, const IdString & obj )
  {
    return str << obj.c_str();
  }

  std::ostream & dumpOn( std::ostream & str, const IdString & obj )
  {
    return str << '(' << obj.id() << ')' << obj.c_str();
  }

  /////////////////////////////////////////////////////////////////
} // namespace zypp
///////////////////////////////////////////////////////////////////
