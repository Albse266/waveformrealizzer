#pragma once
// Minimal iterative radix-2 complex FFT, sized at construction.
#include <cmath>
#include <complex>
#include <vector>

namespace wfr
{
class FFT
{
public:
	explicit FFT( int size ) :
		n( size ),
		twiddle( size / 2 ),
		bitrev( size )
	{
		int bits = 0;
		while( ( 1 << bits ) < n )
			++bits;
		for( int i = 0; i < n; ++i )
		{
			int r = 0;
			for( int b = 0; b < bits; ++b )
				if( i & ( 1 << b ) )
					r |= 1 << ( bits - 1 - b );
			bitrev[ i ] = r;
		}
		const double pi = 3.14159265358979323846;
		for( int k = 0; k < n / 2; ++k )
			twiddle[ k ] = std::polar( 1.0f, (float)( -2.0 * pi * k / n ) );
	}

	int Size() const { return n; }

	// In-place forward transform.
	void Forward( std::vector< std::complex< float > >& data ) const
	{
		for( int i = 0; i < n; ++i )
			if( i < bitrev[ i ] )
				std::swap( data[ i ], data[ bitrev[ i ] ] );
		for( int len = 2; len <= n; len <<= 1 )
		{
			int half = len / 2;
			int step = n / len;
			for( int i = 0; i < n; i += len )
			{
				for( int j = 0; j < half; ++j )
				{
					std::complex< float > u = data[ i + j ];
					std::complex< float > v = data[ i + j + half ] * twiddle[ j * step ];
					data[ i + j ]           = u + v;
					data[ i + j + half ]    = u - v;
				}
			}
		}
	}

private:
	int n;
	std::vector< std::complex< float > > twiddle;
	std::vector< int > bitrev;
};
}// namespace wfr
