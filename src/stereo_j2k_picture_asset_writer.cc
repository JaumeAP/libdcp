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


/** @file  src/stereo_picture_asset_writer.cc
 *  @brief StereoJ2KPictureAssetWriter class
 */


#include "stereo_j2k_picture_asset_writer.h"
#include "crypto_context.h"
#include "dcp_assert.h"
#include "j2k_picture_asset.h"
#include "j2k_picture_asset_writer_common.h"


using std::string;
using namespace dcp;


struct StereoJ2KPictureAssetWriter::ASDCPState : public ASDCPJ2KStateBase
{
	ASDCP::JP2K::MXFSWriter mxf_writer;
};


StereoJ2KPictureAssetWriter::StereoJ2KPictureAssetWriter (J2KPictureAsset* mxf, boost::filesystem::path file, bool overwrite)
	: J2KPictureAssetWriter (mxf, file, overwrite)
	, _state (new StereoJ2KPictureAssetWriter::ASDCPState)
{

}


StereoJ2KPictureAssetWriter::~StereoJ2KPictureAssetWriter()
{
	finalize_on_destruction (_state->mxf_writer, _finalized);
}


void
StereoJ2KPictureAssetWriter::start (uint8_t const * data, int size)
{
	dcp::start (this, _state, _picture_asset, data, size);
	_picture_asset->set_frame_rate (Fraction (_picture_asset->edit_rate().numerator * 2, _picture_asset->edit_rate().denominator));
}


/** Eyes alternate left, right, left...; a frame counts once its right eye has been written */
void
StereoJ2KPictureAssetWriter::advance_eye ()
{
	_next_eye = _next_eye == Eye::LEFT ? Eye::RIGHT : Eye::LEFT;
	if (_next_eye == Eye::LEFT) {
		++_frames_written;
	}
}


J2KFrameInfo
StereoJ2KPictureAssetWriter::write (uint8_t const * data, int size)
{
	DCP_ASSERT (!_finalized);

	if (!_started) {
		start (data, size);
	}

	parse_frame (*_state, data, size);

	auto info = write_frame_info (_state->mxf_writer, _file, [this](std::string* hash) {
		return _state->mxf_writer.WriteFrame (
			_state->frame_buffer,
			_next_eye == Eye::LEFT ? ASDCP::JP2K::SP_LEFT : ASDCP::JP2K::SP_RIGHT,
			_crypto_context->context(),
			_crypto_context->hmac(),
			hash
			);
	});

	advance_eye ();

	return info;
}


void
StereoJ2KPictureAssetWriter::fake_write(J2KFrameInfo const& info)
{
	DCP_ASSERT (_started);
	DCP_ASSERT (!_finalized);

	check_mxf (
		_state->mxf_writer.FakeWriteFrame(info.size, _next_eye == Eye::LEFT ? ASDCP::JP2K::SP_LEFT : ASDCP::JP2K::SP_RIGHT),
		_file,
		"writing"
		);

	advance_eye ();
}


bool
StereoJ2KPictureAssetWriter::finalize ()
{
	if (_started) {
		check_mxf (_state->mxf_writer.Finalize(), _file, "finalizing");
	}

	_picture_asset->_intrinsic_duration = _frames_written;
	return J2KPictureAssetWriter::finalize ();
}
