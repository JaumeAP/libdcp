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


/** @file  src/j2k_transcode.cc
 *  @brief Methods to encode and decode JPEG2000
 */


#include "array_data.h"
#include "j2k_transcode.h"
#include "exceptions.h"
#include "openjpeg_image.h"
#include "dcp_assert.h"
#include <openjpeg.h>
#include <fmt/format.h>
#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <memory>
#include <string>
#include <vector>


using std::min;
using std::pow;
using std::string;
using std::shared_ptr;
using std::vector;
using namespace dcp;


namespace {


/* Owners of the libopenjpeg handles, so that every exit path releases them */
struct CodecDeleter {
	void operator() (opj_codec_t* p) const {
		opj_destroy_codec (p);
	}
};


struct StreamDeleter {
	void operator() (opj_stream_t* p) const {
		opj_stream_destroy (p);
	}
};


using Codec = std::unique_ptr<opj_codec_t, CodecDeleter>;
using Stream = std::unique_ptr<opj_stream_t, StreamDeleter>;


/** Bits that the patched openjpeg puts into errno to report a start-of-compression error */
int const patched_openjpeg_error_bits = 0x61500;


/** libopenjpeg reports errors through a callback that must not throw: the exception would unwind
 *  through its C frames.  The callback records the first message instead and the caller throws it.
 */
void
error_callback (char const * msg, void * data)
{
	auto& error = *static_cast<string*>(data);
	if (error.empty()) {
		error = msg;
	}
}


/** @return the guard bits of the codestream: 2 for 4K, 1 for 2K */
static int
guard_bits (bool fourk)
{
	return fourk ? 2 : 1;
}


class ReadBuffer
{
public:
	ReadBuffer (uint8_t const * data, int64_t size)
		: _data (data)
		, _size (size)
		, _offset (0)
	{}

	static OPJ_SIZE_T read_function (void* buffer, OPJ_SIZE_T nb_bytes, void* data) {
		return reinterpret_cast<ReadBuffer*>(data)->read (buffer, nb_bytes);
	}

	static void free_function (void* data) {
		delete reinterpret_cast<ReadBuffer*>(data);
	}

private:
	OPJ_SIZE_T read (void* buffer, OPJ_SIZE_T nb_bytes)
	{
		int64_t N = min (nb_bytes, _size - _offset);
		memcpy (buffer, _data + _offset, N);
		_offset += N;
		return N;
	}

	uint8_t const * _data;
	OPJ_SIZE_T _size;
	OPJ_SIZE_T _offset;
};


class WriteBuffer
{
public:
	static OPJ_SIZE_T write_function (void* buffer, OPJ_SIZE_T nb_bytes, void* data) {
		return reinterpret_cast<WriteBuffer*>(data)->write(buffer, nb_bytes);
	}

	static OPJ_BOOL seek_function (OPJ_OFF_T nb_bytes, void* data) {
		return reinterpret_cast<WriteBuffer*>(data)->seek(nb_bytes);
	}

	static void free_function (void* data) {
		delete reinterpret_cast<WriteBuffer*>(data);
	}

	ArrayData data () const
	{
		return _data;
	}

private:
	OPJ_SIZE_T write (void* buffer, OPJ_SIZE_T nb_bytes)
	{
		auto const new_offset = _offset + nb_bytes;
		if (new_offset > OPJ_SIZE_T(_data.size())) {
			_data.set_size(new_offset);
		}
		memcpy(_data.data() + _offset, buffer, nb_bytes);
		_offset = new_offset;
		return nb_bytes;
	}

	OPJ_BOOL seek (OPJ_SIZE_T nb_bytes)
	{
		_offset = nb_bytes;
		return OPJ_TRUE;
	}

	ArrayData _data;
	OPJ_SIZE_T _offset = 0;
};


}


shared_ptr<dcp::OpenJPEGImage>
dcp::decompress_j2k (Data const& data, int reduce)
{
	return dcp::decompress_j2k (data.data(), data.size(), reduce);
}


shared_ptr<dcp::OpenJPEGImage>
dcp::decompress_j2k (shared_ptr<const Data> data, int reduce)
{
	return dcp::decompress_j2k (data->data(), data->size(), reduce);
}


shared_ptr<dcp::OpenJPEGImage>
dcp::decompress_j2k (uint8_t const * data, int64_t size, int reduce)
{
	DCP_ASSERT (reduce >= 0);

	uint8_t const jp2_magic[] = {
		0x00,
		0x00,
		0x00,
		0x0c,
		'j',
		'P',
		0x20,
		0x20
	};

	auto format = OPJ_CODEC_J2K;
	if (size >= int (sizeof (jp2_magic)) && memcmp (data, jp2_magic, sizeof (jp2_magic)) == 0) {
		format = OPJ_CODEC_JP2;
	}

	Codec decoder (opj_create_decompress (format));
	if (!decoder) {
		boost::throw_exception(ReadError("could not create JPEG2000 decompressor"));
	}
	opj_dparameters_t parameters;
	opj_set_default_decoder_parameters (&parameters);
	parameters.cp_reduce = reduce;
	if (!opj_setup_decoder (decoder.get(), &parameters)) {
		boost::throw_exception(ReadError("could not set up JPEG2000 decompressor"));
	}

	string error;
	opj_set_error_handler (decoder.get(), error_callback, &error);

	Stream stream (opj_stream_default_create (OPJ_TRUE));
	if (!stream) {
		throw MiscError ("could not create JPEG2000 stream");
	}

	opj_stream_set_read_function (stream.get(), ReadBuffer::read_function);
	opj_stream_set_user_data (stream.get(), new ReadBuffer (data, size), ReadBuffer::free_function);
	opj_stream_set_user_data_length (stream.get(), size);

	opj_image_t* raw_image = nullptr;
	auto const header_ok = opj_read_header (stream.get(), decoder.get(), &raw_image);
	OpenJPEGImage::Ptr image (raw_image, &opj_image_destroy);

	auto const decoded = header_ok && opj_decode (decoder.get(), stream.get(), image.get());
	if (!error.empty()) {
		throw J2KDecompressionError (error);
	}
	if (!decoded) {
		if (format == OPJ_CODEC_J2K) {
			boost::throw_exception(ReadError(fmt::format("could not decode JPEG2000 codestream of {} bytes.", size)));
		} else {
			boost::throw_exception(ReadError(fmt::format("could not decode JP2 file of {} bytes.", size)));
		}
	}

	image->x1 = rint (float(image->x1) / pow (2.0f, reduce));
	image->y1 = rint (float(image->y1) / pow (2.0f, reduce));
	return std::make_shared<OpenJPEGImage>(std::move(image));
}


/** @param comment must outlive the returned parameters: parameters.cp_comment points to it.
 *  compress_j2k() owns it with a unique_ptr that is still alive when the encoder is set up.
 */
static opj_cparameters_t
make_parameters (int bandwidth, int frames_per_second, bool threed, bool fourk, char* comment)
{
	opj_cparameters_t parameters;
	opj_set_default_encoder_parameters (&parameters);
	if (fourk) {
		parameters.numresolution = 7;
	}
	parameters.rsiz = fourk ? OPJ_PROFILE_CINEMA_4K : OPJ_PROFILE_CINEMA_2K;
	parameters.cp_comment = comment;

	/* set max image */
	parameters.max_cs_size = (bandwidth / 8) / frames_per_second;
	if (threed) {
		/* In 3D we have only half the normal bandwidth per eye */
		parameters.max_cs_size /= 2;
	}
	parameters.max_comp_size = parameters.max_cs_size / 1.25;
	parameters.tcp_numlayers = 1;
	parameters.tcp_mct = 1;
#ifdef LIBDCP_HAVE_NUMGBITS
	parameters.numgbits = guard_bits (fourk);
#endif
	return parameters;
}


/** @return The extra options to pass to the encoder, as "NAME=VALUE" strings */
static vector<string>
extra_options (bool fourk)
{
	vector<string> options;
#ifndef LIBDCP_HAVE_NUMGBITS
	options.push_back (fmt::format("GUARD_BITS={}", guard_bits (fourk)));
#endif
	return options;
}


ArrayData
dcp::compress_j2k(
	shared_ptr<const OpenJPEGImage> xyz,
	int bandwidth,
	int frames_per_second,
	bool threed,
	bool fourk,
	string comment
	)
{
	if (comment.empty()) {
		/* asdcplib complains with "Illegal data size" when reading frames encoded with an empty comment */
		throw MiscError("compress_j2k comment can not be an empty string");
	}

	std::unique_ptr<char, decltype(&std::free)> cp_comment (strdup(comment.c_str()), &std::free);
	auto parameters = make_parameters (bandwidth, frames_per_second, threed, fourk, cp_comment.get());

	Codec encoder (opj_create_compress (OPJ_CODEC_J2K));
	if (!encoder) {
		throw MiscError ("could not create JPEG2000 encoder");
	}

	string error;
	opj_set_error_handler (encoder.get(), error_callback, &error);
	auto const check_error = [&error] {
		if (!error.empty()) {
			throw MiscError (error.c_str());
		}
	};

	/* Setup the encoder parameters using the current image and user parameters */
	auto const setup_ok = opj_setup_encoder (encoder.get(), &parameters, xyz->opj_image());
	check_error ();
	if (!setup_ok) {
		throw MiscError ("could not set up JPEG2000 encoder");
	}

	auto const options = extra_options (fourk);
	if (!options.empty()) {
		vector<char const*> option_pointers;
		for (auto const& option: options) {
			option_pointers.push_back (option.c_str());
		}
		option_pointers.push_back (nullptr);
		auto const options_ok = opj_encoder_set_extra_options (encoder.get(), option_pointers.data());
		check_error ();
		if (!options_ok) {
			throw MiscError ("could not set JPEG2000 encoder options");
		}
	}

	Stream stream (opj_stream_default_create (OPJ_FALSE));
	if (!stream) {
		throw MiscError ("could not create JPEG2000 stream");
	}

	auto buffer = new WriteBuffer ();
	opj_stream_set_write_function (stream.get(), WriteBuffer::write_function);
	opj_stream_set_seek_function (stream.get(), WriteBuffer::seek_function);
	opj_stream_set_user_data (stream.get(), buffer, WriteBuffer::free_function);

	auto const started = opj_start_compress (encoder.get(), xyz->opj_image(), stream.get());
	check_error ();
	if (!started) {
		if ((errno & patched_openjpeg_error_bits) == patched_openjpeg_error_bits) {
			/* We've had one of the magic error codes from our patched openjpeg */
			boost::throw_exception (StartCompressionError (errno & 0xff));
		} else {
			boost::throw_exception (StartCompressionError ());
		}
	}

	auto const encoded = opj_encode (encoder.get(), stream.get());
	check_error ();
	if (!encoded) {
		throw MiscError ("JPEG2000 encoding failed");
	}

	auto const ended = opj_end_compress (encoder.get(), stream.get());
	check_error ();
	if (!ended) {
		throw MiscError ("could not end JPEG2000 encoding");
	}

	/* The stream (and with it the buffer) is released when this function returns; the ArrayData returned
	 * keeps the encoded bytes alive.
	 */
	return buffer->data ();
}
