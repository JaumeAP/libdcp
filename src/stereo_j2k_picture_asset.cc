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


/** @file  src/stereo_picture_asset.cc
 *  @brief StereoJ2KPictureAsset class
 */


#include "dcp_assert.h"
#include "equality_options.h"
#include "exceptions.h"
#include "j2k_mxf_open.h"
#include "stereo_j2k_picture_asset.h"
#include "stereo_j2k_picture_asset_reader.h"
#include "stereo_j2k_picture_asset_writer.h"
#include "stereo_j2k_picture_frame.h"
#include <asdcp/AS_DCP.h>


using std::string;
using std::shared_ptr;
using std::dynamic_pointer_cast;
using namespace dcp;


StereoJ2KPictureAsset::StereoJ2KPictureAsset (boost::filesystem::path file)
	: J2KPictureAsset (file)
{
	Kumu::FileReaderFactory factory;
	ASDCP::JP2K::MXFSReader reader(factory);
	open_j2k_mxf (reader, file);

	read_picture_descriptor (j2k_picture_descriptor (reader));
	_id = read_writer_info (j2k_writer_info (reader));
}


StereoJ2KPictureAsset::StereoJ2KPictureAsset (Fraction edit_rate, Standard standard)
	: J2KPictureAsset (edit_rate, standard)
{

}


shared_ptr<J2KPictureAssetWriter>
StereoJ2KPictureAsset::start_write(boost::filesystem::path file, Behaviour behaviour)
{
	return shared_ptr<StereoJ2KPictureAssetWriter>(new StereoJ2KPictureAssetWriter(this, file, behaviour == Behaviour::OVERWRITE_EXISTING));
}


shared_ptr<StereoJ2KPictureAssetReader>
StereoJ2KPictureAsset::start_read () const
{
	return shared_ptr<StereoJ2KPictureAssetReader> (new StereoJ2KPictureAssetReader(this, key(), standard()));
}


bool
StereoJ2KPictureAsset::equals(shared_ptr<const Asset> other, EqualityOptions const& opt, NoteHandler note) const
{
	auto other_picture = dynamic_pointer_cast<const StereoJ2KPictureAsset> (other);
	if (!other_picture) {
		return false;
	}

	Kumu::FileReaderFactory factory;
	ASDCP::JP2K::MXFSReader reader_A(factory);
	DCP_ASSERT (file());
	open_j2k_mxf (reader_A, *file());

	ASDCP::JP2K::MXFSReader reader_B(factory);
	DCP_ASSERT (other->file());
	open_j2k_mxf (reader_B, *other->file());

	auto const desc_A = j2k_picture_descriptor (reader_A);
	auto const desc_B = j2k_picture_descriptor (reader_B);
	if (!descriptor_equals (desc_A, desc_B, note)) {
		return false;
	}

	auto const reader = start_read ();
	auto const other_reader = other_picture->start_read ();

	return compare_frames (
		_intrinsic_duration, other_picture->intrinsic_duration(), opt, note,
		[&](int i, NoteHandler frame_note) {
			auto const frame_A = reader->get_frame (i);
			auto const frame_B = other_reader->get_frame (i);

			auto const left = frame_buffer_equals (
				i, opt, frame_note,
				frame_A->left()->data(), frame_A->left()->size(),
				frame_B->left()->data(), frame_B->left()->size()
				);
			if (!left && !opt.keep_going) {
				return false;
			}

			auto const right = frame_buffer_equals (
				i, opt, frame_note,
				frame_A->right()->data(), frame_A->right()->size(),
				frame_B->right()->data(), frame_B->right()->size()
				);
			return left && right;
		});
}


bool
StereoJ2KPictureAsset::can_be_read() const
{
	if (!MXF::can_be_read()) {
		return false;
	}

	try {
		auto reader = start_read();
		reader->set_check_hmac(false);
		reader->get_frame(0)->xyz_image(Eye::LEFT);
	} catch (dcp::ReadError&) {
		return false;
	} catch (dcp::MiscError&) {
		return false;
	}

	return true;
}
