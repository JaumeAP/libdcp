/*
    Copyright (C) 2012-2021 Carl Hetherington <cth@carlh.net>

    This file is part of libdcp.

    libdcp is free software; you can redistribute it and/or modify
    it under the terms of the GNU General Public License as published by
    the Free Software Foundation; either version 2 of the License, or
    (at your option) any later version.

    libdcp is distributed in the hope that it will be useful,
    but WITHOUT ANY WARRANTY; without even the implied warranty of
    MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
    GNU General Public License for more details.

    You should have received a copy of the GNU General Public License
    along with libdcp.  If not, see <http://www.gnu.org/licenses/>.

    In addition, as a special exception, the copyright holders give
    permission to link the code of portions of this program with the
    OpenSSL library under certain conditions as described in each
    individual source file, and distribute linked combinations
    including the two.

    You must obey the GNU General Public License in all respects
    for all of the code used other than OpenSSL.  If you modify
    file(s) with this exception, you may extend this exception to your
    version of the file(s), but you are not obligated to do so.  If you
    do not wish to do so, delete this exception statement from your
    version.  If you delete this exception statement from all source
    files in the program, then also delete it here.
*/


/** @file  src/openjpeg_image.cc
 *  @brief OpenJPEGImage class
 */


#include "openjpeg_image.h"
#include "dcp_assert.h"
#include <openjpeg.h>
#include <cstdlib>
#include <cstring>
#include <stdexcept>
#include <vector>


using std::vector;
using namespace dcp;


namespace {


/** Number of components in an XYZ or RGB DCP image */
int const components = 3;


/** Bit depth of the components of an XYZ or RGB DCP image */
int const bit_depth = 12;


/** @return Component c of image, checking that c is one of the components of a DCP image */
opj_image_comp_t const&
component (opj_image_t const * image, int c)
{
	DCP_ASSERT (c >= 0 && c < components);
	return image->comps[c];
}


}


OpenJPEGImage::OpenJPEGImage (Ptr image)
	: _opj_image (image.release())
{
	DCP_ASSERT (_opj_image->numcomps == components);
}


OpenJPEGImage::OpenJPEGImage (OpenJPEGImage const & other)
{
	auto const& src = *other._opj_image;

	vector<opj_image_cmptparm_t> cmptparm (src.numcomps);
	for (OPJ_UINT32 i = 0; i < src.numcomps; ++i) {
		auto const& c = src.comps[i];
		cmptparm[i].dx = c.dx;
		cmptparm[i].dy = c.dy;
		cmptparm[i].w = c.w;
		cmptparm[i].h = c.h;
		cmptparm[i].x0 = c.x0;
		cmptparm[i].y0 = c.y0;
		cmptparm[i].prec = c.prec;
		cmptparm[i].sgnd = c.sgnd;
	}

	/* opj_image_create allocates each component's data at its own size, so copies of images with a
	 * non-zero origin or a reduced size are sized correctly.
	 */
	/* Owned by a unique_ptr until the copy is complete, so a throw below does not leak it */
	Ptr image (opj_image_create (src.numcomps, cmptparm.data(), src.color_space), &opj_image_destroy);
	if (!image) {
		throw std::runtime_error ("could not create libopenjpeg image");
	}

	image->x0 = src.x0;
	image->y0 = src.y0;
	image->x1 = src.x1;
	image->y1 = src.y1;

	for (OPJ_UINT32 i = 0; i < src.numcomps; ++i) {
		auto const& c = src.comps[i];
		DCP_ASSERT (c.data);
		auto& dest = image->comps[i];
		dest.resno_decoded = c.resno_decoded;
		dest.factor = c.factor;
		dest.alpha = c.alpha;
		memcpy (dest.data, c.data, size_t(c.w) * c.h * sizeof (OPJ_INT32));
	}

	if (src.icc_profile_len > 0) {
		image->icc_profile_buf = reinterpret_cast<OPJ_BYTE*> (malloc (src.icc_profile_len));
		DCP_ASSERT (image->icc_profile_buf);
		memcpy (image->icc_profile_buf, src.icc_profile_buf, src.icc_profile_len);
		image->icc_profile_len = src.icc_profile_len;
	}

	_opj_image = image.release();
}


OpenJPEGImage::OpenJPEGImage (Size size)
{
	create (size);
}


OpenJPEGImage::OpenJPEGImage (uint8_t const * data_16, dcp::Size size, int stride)
{
	create (size);

	int jn = 0;
	for (int y = 0; y < size.height; ++y) {
		uint16_t const * p = reinterpret_cast<uint16_t const *> (data_16 + y * stride);
		for (int x = 0; x < size.width; ++x) {
			/* Truncate 16-bit to 12-bit */
			_opj_image->comps[0].data[jn] = *p++ >> 4;
			_opj_image->comps[1].data[jn] = *p++ >> 4;
			_opj_image->comps[2].data[jn] = *p++ >> 4;
			++jn;
		}
	}
}


void
OpenJPEGImage::create (Size size)
{
	opj_image_cmptparm_t cmptparm[components];

	for (int i = 0; i < components; ++i) {
		cmptparm[i].dx = 1;
		cmptparm[i].dy = 1;
		cmptparm[i].w = size.width;
		cmptparm[i].h = size.height;
		cmptparm[i].x0 = 0;
		cmptparm[i].y0 = 0;
		cmptparm[i].prec = bit_depth;
		cmptparm[i].bpp = bit_depth;
		cmptparm[i].sgnd = 0;
	}

	/* XXX: is this _SRGB right? */
	_opj_image = opj_image_create (components, &cmptparm[0], OPJ_CLRSPC_SRGB);
	if (_opj_image == nullptr) {
		throw std::runtime_error ("could not create libopenjpeg image");
	}

	_opj_image->x0 = 0;
	_opj_image->y0 = 0;
	_opj_image->x1 = size.width;
	_opj_image->y1 = size.height;
}


OpenJPEGImage::~OpenJPEGImage ()
{
	opj_image_destroy (_opj_image);
}


int *
OpenJPEGImage::data (int c) const
{
	return component (_opj_image, c).data;
}


dcp::Size
OpenJPEGImage::size () const
{
	return dcp::Size (
		static_cast<int>(_opj_image->x1 - _opj_image->x0),
		static_cast<int>(_opj_image->y1 - _opj_image->y0)
		);
}


int
OpenJPEGImage::precision (int c) const
{
	return component (_opj_image, c).prec;
}


int
OpenJPEGImage::factor (int c) const
{
	return component (_opj_image, c).factor;
}


bool
OpenJPEGImage::srgb () const
{
	return _opj_image->color_space == OPJ_CLRSPC_SRGB;
}
