/*
    Copyright (C) 2021 Carl Hetherington <cth@carlh.net>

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


/** @file  src/verify_j2k.cc
 *  @brief Verification that JPEG2000 files meet requirements
 */


#include "data.h"
#include "raw_convert.h"
#include "verify.h"
#include "verify_j2k.h"
#include <openjpeg.h>
#include <fmt/format.h>
#include <cmath>
#include <memory>
#include <vector>


using std::shared_ptr;
using std::runtime_error;
using std::string;
using std::vector;
using boost::optional;
using dcp::raw_convert;


namespace dcp {
namespace {


class InvalidCodestream : public runtime_error
{
public:
	InvalidCodestream (string note)
		: runtime_error(note)
	{}
};


enum class Marker : uint8_t {
	SOC = 0x4f,
	SIZ = 0x51,
	COD = 0x52,
	COC = 0x53,
	TLM = 0x55,
	QCD = 0x5c,
	QCC = 0x5d,
	POC = 0x5f,
	COM = 0x64,
	SOT = 0x90,
	SOD = 0x93,
	EOC = 0xd9
		};


/** Every value of Marker: keep this list next to the enum when a marker is added */
constexpr Marker all_markers[] = {
	Marker::SOC, Marker::SIZ, Marker::COD, Marker::COC, Marker::TLM, Marker::QCD,
	Marker::QCC, Marker::POC, Marker::COM, Marker::SOT, Marker::SOD, Marker::EOC
};


optional<Marker>
marker_from_id (uint8_t id)
{
	for (auto const m: all_markers) {
		if (static_cast<uint8_t>(m) == id) {
			return m;
				}
			}
			return {};
			}


/** Bounds-checked reader over the bytes of a codestream */
class CodestreamReader
{
public:
	CodestreamReader (uint8_t const * begin, uint8_t const * end)
		: _ptr (begin)
		, _end (end)
	{}

	bool at_end () const {
		return _ptr >= _end;
	}

	uint8_t peek () const {
		return *_ptr;
	}

	uint8_t get_8 () {
		require_remaining (1);
		return *_ptr++;
	}

	int get_16 () {
		require_remaining (2);
		auto const a = *_ptr++;
		auto const b = *_ptr++;
		return b | (a << 8);
	}

	uint32_t get_32 () {
		require_remaining (4);
		uint32_t const a = *_ptr++;
		uint32_t const b = *_ptr++;
		uint32_t const c = *_ptr++;
		uint32_t const d = *_ptr++;
		return d | (c << 8) | (b << 16) | (a << 24);
	}

	/** Throw InvalidCodestream, with `note` formatted with the found value, if `found` is not `expected` */
	template <class T>
	static void check_value (T found, T expected, string const& note) {
		if (found != expected) {
			throw InvalidCodestream(fmt::format(fmt::runtime(note), found));
		}
	}

	void require_8 (uint8_t value, string const& note) {
		check_value<uint8_t>(get_8(), value, note);
	}

	void require_16 (int value, string const& note) {
		check_value<int>(get_16(), value, note);
	}

	void require_32 (uint32_t value, string const& note) {
		check_value<uint32_t>(get_32(), value, note);
	}

	/** Skip the rest of a marker segment of n bytes, refusing lengths that run past the end */
	void skip (int n) {
		if (n < 0 || n > _end - _ptr) {
			throw InvalidCodestream("invalid marker segment length");
		}
		_ptr += n;
	}

	/** Advance to the next marker (0xff followed by a byte >= 0x90) or to the end */
	void skip_to_next_marker () {
		while (_ptr < (_end - 1) && (_ptr[0] != 0xff || _ptr[1] < 0x90)) {
			++_ptr;
		}
	}

private:
	void require_remaining (ptrdiff_t n) const {
		if (_end - _ptr < n) {
				throw InvalidCodestream ("unexpected end of file");
			}
	}

	uint8_t const * _ptr;
	uint8_t const * _end;
		};


/** Values that a DCP codestream must have, which depend on whether it is 2K or 4K */
struct ProfileParams {
	int tile_parts;
	int guard_bits;
	int cod_transform_levels;
	int cod_precinct_sizes;
	int poc_markers;
	bool fourk;
		};


constexpr ProfileParams profile_2k { 3, 1, 5, 6, 0, false };
constexpr ProfileParams profile_4k { 6, 2, 6, 7, 1, true };

/** Bitrate limit of a picture frame in bits per second, from which the largest frame size is derived */
constexpr double max_bitrate = 200e6;
/** Length of the SIZ marker segment without components */
constexpr int siz_marker_length = 47;
/** Bit depth of components: the stored value is the depth minus one */
constexpr uint8_t bit_depth_minus_one = 12 - 1;
/** Precinct size bytes: 0x77 for the first resolution, 0x88 for the others */
constexpr uint8_t precinct_size_first = 0x77;
constexpr uint8_t precinct_size_other = 0x88;


/** One of the POC marker fields: its name, width in bits and the value required by the DCP profile */
struct PocField {
	char const * name;
	int width;
	int expected;
		};


constexpr PocField poc_fields[] = {
	{ "length", 16, 16 },
	{ "RSpoc", 8, 0 },
	{ "CSpoc", 8, 0 },
	{ "LYEpoc", 16, 1 },
	{ "REpoc", 8, 6 },
	{ "CEpoc", 8, 3 },
	{ "Ppoc", 8, 4 },
	{ "second RSpoc", 8, 6 },
	{ "second CSpoc", 8, 0 },
	{ "second LYEpoc", 16, 1 },
	{ "second REpoc", 8, 7 },
	{ "second CEpoc", 8, 3 },
	{ "second Ppoc", 8, 4 },
		};


class CodestreamVerifier
{
public:
	CodestreamVerifier (uint8_t const * begin, uint8_t const * end, int frame_index, int frame_rate, vector<VerificationNote>& notes)
		: _reader (begin, end)
		, _frame_index (frame_index)
		, _frame_rate (frame_rate)
		, _max_tile_part_size (std::floor(max_bitrate / (8 * frame_rate)))
		, _notes (notes)
	{}

	void run ()
	{
		require_marker (Marker::SOC, "SOC");
		require_marker (Marker::SIZ, "SIZ");
		read_siz ();
		read_markers ();
		check_counts ();
	}

private:
	/** @return The value for the 2K profile or for the 4K profile */
	template <class T>
	T for_profile (T two_k, T four_k) const {
		return _profile.fourk ? four_k : two_k;
	}

	void add (VerificationNote note) {
		_notes.push_back (note);
	}

	void require_marker (Marker marker, char const * name) {
		if (_reader.at_end() || _reader.peek() != 0xff) {
			throw InvalidCodestream ("missing marker start byte");
		}
		_reader.get_8 ();
		if (_reader.at_end() || _reader.peek() != static_cast<uint8_t>(marker)) {
			throw InvalidCodestream (string("missing_marker ") + name);
		}
		_reader.get_8 ();
	}

	void read_siz ()
	{
		auto const L_siz = _reader.get_16();
		if (L_siz != siz_marker_length) {
			throw InvalidCodestream("unexpected SIZ size " + fmt::to_string(L_siz));
		}

		// Codestream capabilities (CA, or Rsiz)
		auto const rsiz = _reader.get_16();
		auto const image_width = _reader.get_32();
		auto const image_height = _reader.get_32();
		auto const fourk = image_width > 2048;
		_profile = fourk ? profile_4k : profile_2k;
		if (!fourk && rsiz != OPJ_PROFILE_CINEMA_2K) {
			add(VerificationNote(VerificationNote::Code::INVALID_JPEG2000_RSIZ_FOR_2K).set_capabilities(rsiz));
		} else if (fourk && rsiz != OPJ_PROFILE_CINEMA_4K) {
			add(VerificationNote(VerificationNote::Code::INVALID_JPEG2000_RSIZ_FOR_4K).set_capabilities(rsiz));
		}
		_reader.require_32 (0, "invalid top-left image x coordinate {}");
		_reader.require_32 (0, "invalid top-left image y coordinate {}");
		auto const tile_width = _reader.get_32();
		auto const tile_height = _reader.get_32();
		if (tile_width != image_width || tile_height != image_height) {
			add({ VerificationNote::Code::INVALID_JPEG2000_TILE_SIZE });
		}
		_reader.require_32 (0, "invalid tile anchor x coordinate {}");
		_reader.require_32 (0, "invalid tile anchor y coordinate {}");
		_reader.require_16 (3, "invalid component count {}");
		for (auto i = 0; i < 3; ++i) {
			_reader.require_8 (bit_depth_minus_one, "invalid bit depth {}");
			_reader.require_8 (1, "invalid horizontal subsampling factor {}");
			_reader.require_8 (1, "invalid vertical subsampling factor {}");
		}
		}

	void read_markers ()
		{
		while (!_reader.at_end()) {
			_reader.require_8(0xff, "missing marker start byte");
			auto const id = _reader.get_8();
			auto const marker = marker_from_id (id);
			if (!marker) {
				throw InvalidCodestream(fmt::format("unknown marker {:02x}", id));
				}

			switch (*marker) {
			case Marker::SOT:
				read_sot ();
				break;
			case Marker::SOD:
				_reader.skip_to_next_marker ();
				break;
			case Marker::SIZ:
				throw InvalidCodestream ("duplicate SIZ marker");
			case Marker::COD:
				read_cod ();
				break;
			case Marker::COC:
				read_coc ();
				break;
			case Marker::QCD:
				read_qcd ();
				break;
			case Marker::TLM:
				_reader.skip (_reader.get_16() - 2);
				_tlm = true;
				break;
			case Marker::QCC:
			case Marker::COM:
				_reader.skip (_reader.get_16() - 2);
				break;
			case Marker::POC:
				read_poc ();
				break;
			case Marker::SOC:
			case Marker::EOC:
				break;
				}
		}
	}

	void read_sot ()
	{
		_reader.require_16(10, "invalid SOT size {}");
		_reader.get_16(); // tile index
		auto const tile_part_length = _reader.get_32();
		auto const tile_part_index = _reader.get_8();
		auto const tile_parts = _reader.get_8();
		if (tile_parts != _profile.tile_parts) {
			add(VerificationNote(for_profile(
				VerificationNote::Code::INVALID_JPEG2000_TILE_PARTS_FOR_2K,
				VerificationNote::Code::INVALID_JPEG2000_TILE_PARTS_FOR_4K
				)).set_tile_parts(tile_parts));
		}
		if (tile_part_length > _max_tile_part_size) {
					VerificationNote note{VerificationNote::Code::INVALID_JPEG2000_TILE_PART_SIZE};
			note.set_frame(_frame_index);
			note.set_frame_rate(dcp::Fraction(_frame_rate, 1));
					note.set_component(tile_part_index);
					note.set_size_in_bytes(tile_part_length);
			add(note);
				}
		_main_header_finished = true;
				}

	void read_cod ()
	{
		++_num_COD;
		_reader.get_16(); // length
		_reader.require_8(1, "invalid coding style {}");
		_reader.require_8(4, "invalid progression order {}"); // CPRL
		_reader.require_16(1, "invalid quality layers count {}");
		_reader.require_8(1, "invalid multi-component transform flag {}");
		_reader.require_8(_profile.cod_transform_levels, "invalid number of transform levels {}");
		auto const log_code_block_width = _reader.get_8();
				if (log_code_block_width != 3) {
			add(VerificationNote(VerificationNote::Code::INVALID_JPEG2000_CODE_BLOCK_WIDTH).set_code_block_width(4 * (2 << log_code_block_width)));
				}
		auto const log_code_block_height = _reader.get_8();
				if (log_code_block_height != 3) {
			add(VerificationNote(VerificationNote::Code::INVALID_JPEG2000_CODE_BLOCK_HEIGHT).set_code_block_height(4 * (2 << log_code_block_height)));
				}
		_reader.require_8(0, "invalid mode variations");
		_reader.require_8(0, "invalid wavelet transform type {}"); // 9/7 irreversible
		require_precinct_sizes(_profile.cod_precinct_sizes);
				}

	void read_coc ()
	{
		_reader.get_16(); // length
		auto const coc_component_number = _reader.get_8();
				/* I don't know if this is really a requirement, but it seems to make sense that there should only
				 * be components 0, 1 and 2.  DoM bug #2395 is about a DCP with COC component number 1 which seems
				 * like it should be OK.
				 */
				if (coc_component_number > 2) {
			throw InvalidCodestream(fmt::format("invalid COC component number {}", coc_component_number));
				}
		_reader.require_8(1, "invalid coding style {}");
		_reader.require_8(5, "invalid number of transform levels {}");
		_reader.require_8(3, "invalid code block width exponent {}");
		_reader.require_8(3, "invalid code block height exponent {}");
		_reader.require_8(0, "invalid mode variations");
		require_precinct_sizes(6);
				}

	void read_qcd ()
	{
		++_num_QCD;
		auto const L_qcd = _reader.get_16();
		auto const quantization_style = _reader.get_8();
		int const guard_bits = (quantization_style >> 5) & 7;
		if (guard_bits != _profile.guard_bits) {
			add(VerificationNote(for_profile(
				VerificationNote::Code::INVALID_JPEG2000_GUARD_BITS_FOR_2K,
				VerificationNote::Code::INVALID_JPEG2000_GUARD_BITS_FOR_4K
				)).set_guard_bits(guard_bits));
					}
		_reader.skip (L_qcd - 3);
					}

	void read_poc ()
	{
		if (_main_header_finished) {
			++_num_POC_after_main;
		} else {
			++_num_POC_in_main;
		}

		for (auto const& field: poc_fields) {
			auto const found = field.width == 16 ? _reader.get_16() : _reader.get_8();
			if (found != field.expected) {
				add(VerificationNote(VerificationNote::Code::INCORRECT_JPEG2000_POC_MARKER)
					.set_poc_marker(found)
					.set_error(fmt::format("invalid {} {}", field.name, found)));
			}
			}
		}

	/** Precinct sizes are 0x77 for the first resolution and 0x88 for the others */
	void require_precinct_sizes (int count)
	{
		_reader.require_8(precinct_size_first, "invalid precinct size {}");
		for (auto i = 1; i < count; ++i) {
			_reader.require_8(precinct_size_other, "invalid precinct size {}");
		}
	}

	void check_counts ()
	{
		if (_num_COD == 0) {
			throw InvalidCodestream("no COD marker found");
		}
		if (_num_COD > 1) {
			throw InvalidCodestream("more than one COD marker found");
		}
		if (_num_QCD == 0) {
			throw InvalidCodestream("no QCD marker found");
		}
		if (_num_QCD > 1) {
			throw InvalidCodestream("more than one QCD marker found");
		}
		if (_num_POC_in_main != _profile.poc_markers) {
			add(VerificationNote(for_profile(
				VerificationNote::Code::INCORRECT_JPEG2000_POC_MARKER_COUNT_FOR_2K,
				VerificationNote::Code::INCORRECT_JPEG2000_POC_MARKER_COUNT_FOR_4K
				)).set_poc_markers(_num_POC_in_main));
		}
		if (_num_POC_after_main != 0) {
			add({ VerificationNote::Code::INVALID_JPEG2000_POC_MARKER_LOCATION });
		}
		if (!_tlm) {
			add({ VerificationNote::Code::MISSING_JPEG2000_TLM_MARKER });
		}
		}

	CodestreamReader _reader;
	int _frame_index;
	int _frame_rate;
	unsigned int _max_tile_part_size;
	vector<VerificationNote>& _notes;

	ProfileParams _profile = profile_2k;
	bool _main_header_finished = false;
	bool _tlm = false;
	int _num_COD = 0;
	int _num_QCD = 0;
	/** number of POC markers in the main header */
	int _num_POC_in_main = 0;
	/** number of POC markers after the main header */
	int _num_POC_after_main = 0;
};


}
}


void
dcp::verify_j2k(shared_ptr<const Data> j2k, int start_index, int frame_index, int frame_rate, vector<VerificationNote>& notes)
{
	/* See ITU-T T800 (visible on https://github.com/Ymagis/ClairMeta/issues/130) */
	try {
		CodestreamVerifier(j2k->data(), j2k->data() + j2k->size(), frame_index, frame_rate, notes).run();
	}
	catch (InvalidCodestream const& e)
	{
		VerificationNote note(VerificationNote(VerificationNote::Code::INVALID_JPEG2000_CODESTREAM).set_error(e.what()));
		note.set_frame(start_index + frame_index);
		note.set_frame_rate(dcp::Fraction(frame_rate, 1));
		notes.push_back(note);
	}
}
