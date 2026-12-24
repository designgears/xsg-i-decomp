// Included into paraLLEl-GS's gs_interface.cpp (CMakeLists.txt): the vertices of a PACKED triangle strip of
// ST, RGBAQ, XYZF2 -- every native batch, twice (the frame's GS and the ownership GS) -- without asking about
// each triangle what only a register write can change.  It starts when the triangle before left nothing dirty,
// and does what vertex_kick_xyzf, drawing_kick_append and shift_vertex_queue do for a plain triangle.  A triangle
// that is anything else (a possible half of a sprite, one that grows the pass's bounding box, the last one a flush
// has room for) is not taken: the caller does it the long way and comes back.  Returns the vertices taken.
#include <smmintrin.h>

namespace ParallelGS
{
uint32_t GSInterface::packed_strip_fast(const uint8_t *words, uint32_t num_vertices)
{
	static_assert(sizeof(VertexPosition) == 16 && sizeof(VertexAttribute) == 24 && sizeof(PrimitiveAttribute) == 32,
	              "the layouts below");
	const auto &prim = registers.prim.desc;
	const auto &ctx = registers.ctx[prim.CTXT];
	const auto &inst = render_pass.instances[render_pass.current_instance];
	if (state_tracker.degenerate_draw || render_pass.is_color_feedback || render_pass.is_depth_feedback ||
	    render_pass.is_potential_feedback || render_pass.can_fb_wraparound || prim.enables_aa1())
		return 0;
	if (prim.TME && (state_tracker.texflush_counter_pending ||
	                 state_tracker.texflush_counter != state_tracker.last_texture_index_valid_at_texflush ||
	                 (transfer_state.host_to_local_active && transfer_state.received() > transfer_state.last_flushed_qwords)))
		return 0;
	const bool z_sensitive = state_is_z_sensitive();
	const uint32_t write_mask = ~ctx.frame.desc.FBMSK;
	if ((z_sensitive && (!inst.z_sensitive || (ctx.zbuf.desc.ZMSK == 0 && !inst.z_write))) ||
	    (write_mask & inst.color_write_mask) != write_mask)
		return 0;

	const auto &tmpl = state_tracker.prim_template;
	const uint32_t alpha = (ctx.alpha.desc.FIX << ALPHA_AFIX_OFFSET) | (ctx.test.desc.AREF << ALPHA_AREF_OFFSET);
	const uint32_t state = tmpl.state | (render_pass.current_instance << STATE_VERTEX_RENDER_PASS_INSTANCE_OFFSET);
	const __m128i prim0 = _mm_set_epi32(int(tmpl.tex), int(state), 0, 0);   // (bb below)
	const __m128i prim1 = _mm_set_epi32(int(registers.fogcol.words[0]), int(uint32_t(ctx.frame.desc.FBMSK)), int(alpha), int(tmpl.tex2));

	const __m128i ofs = _mm_set_epi32(0, 0, render_pass.ofy, render_pass.ofx);
	const __m128i lo_bias = _mm_set1_epi32(render_pass.field_aware_rendering ? 0 : (1 << int(PGS_SUBPIXEL_BITS - sampling_rate_y_log2)) - 1);
	const __m128i one = _mm_set1_epi32(1);
	const __m128i sci_lo = _mm_set_epi32(0, 0, render_pass.scissor_lo.y, render_pass.scissor_lo.x);
	const __m128i sci_hi = _mm_set_epi32(0, 0, render_pass.scissor_hi.y, render_pass.scissor_hi.x);
	const __m128i bb_lo = _mm_set_epi32(0, 0, inst.bb.y, inst.bb.x), bb_hi = _mm_set_epi32(0, 0, inst.bb.w, inst.bb.z);
	const __m128i xy = _mm_set_epi32(0, 0, 0xffff, 0xffff);
	const __m128i stq = _mm_set_epi32(0, -1, -1, -1);
	const __m128i rgba8 = _mm_set_epi8(12, 8, 4, 0, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1);
	const uint64_t uv = uint64_t(uint32_t(registers.uv.desc.U) | uint32_t(registers.uv.desc.V) << 16) << 32;

	// The queue: [0] the oldest.
	__m128i p[3], a[3];
	uint64_t f[3];
	uint32_t count = vertex_queue.count, i = 0, done = render_pass.primitive_count;
	for (uint32_t k = 0; k < count; k++)
	{
		p[k] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(&vertex_queue.pos[k]));
		a[k] = _mm_loadu_si128(reinterpret_cast<const __m128i *>(&vertex_queue.attr[k]));
		memcpy(&f[k], reinterpret_cast<const uint8_t *>(&vertex_queue.attr[k]) + 16, 8);
	}

	for (; i < num_vertices; i++, words += 48)
	{
		if (count == 3)
		{
			p[0] = p[1]; a[0] = a[1]; f[0] = f[1];
			p[1] = p[2]; a[1] = a[2]; f[1] = f[2];
			count = 2;
		}
		const __m128i st = _mm_loadu_si128(reinterpret_cast<const __m128i *>(words));
		const __m128i rgba = _mm_loadu_si128(reinterpret_cast<const __m128i *>(words + 16));
		const __m128i xyzf = _mm_loadu_si128(reinterpret_cast<const __m128i *>(words + 32));
		const uint32_t fw = uint32_t(_mm_extract_epi32(xyzf, 3));
		const __m128i z = _mm_and_si128(_mm_srli_epi32(xyzf, 4), _mm_set1_epi32(0xffffff));
		p[count] = _mm_blend_epi16(_mm_sub_epi32(_mm_and_si128(xyzf, xy), ofs), z, 0x30);
		a[count] = _mm_or_si128(_mm_and_si128(st, stq), _mm_shuffle_epi8(rgba, rgba8));
		f[count] = uint64_t(uint32_t(_mm_cvtsi128_si32(_mm_castps_si128(_mm_cvtsi32_ss(_mm_setzero_ps(), int((fw >> 4) & 0xff)))))) | uv;
		count++;
		if (count < 3 || (fw & 0x8000))
			continue;

		const __m128i lo = _mm_max_epi32(_mm_srai_epi32(_mm_add_epi32(_mm_min_epi32(_mm_min_epi32(p[0], p[1]), p[2]), lo_bias), int(PGS_SUBPIXEL_BITS)), sci_lo);
		const __m128i hi = _mm_min_epi32(_mm_srai_epi32(_mm_sub_epi32(_mm_max_epi32(_mm_max_epi32(p[0], p[1]), p[2]), one), int(PGS_SUBPIXEL_BITS)), sci_hi);
		if (_mm_movemask_ps(_mm_castsi128_ps(_mm_cmpgt_epi32(lo, hi))) & 3)
			continue;   // clipped away
		const __m128i flat = _mm_and_si128(_mm_cmpeq_epi32(p[0], p[1]), _mm_cmpeq_epi32(p[1], p[2]));
		const __m128i grows = _mm_or_si128(_mm_cmpgt_epi32(bb_lo, lo), _mm_cmpgt_epi32(hi, bb_hi));
		if ((_mm_movemask_ps(_mm_castsi128_ps(flat)) & 4) || (_mm_movemask_ps(_mm_castsi128_ps(grows)) & 3) || done + 1 >= MaxPrimitivesPerFlush)
		{
			count = 2;   // not this vertex
			break;
		}

		const __m128i bb = _mm_unpacklo_epi64(lo, hi);
		auto *out = reinterpret_cast<__m128i *>(render_pass.prim + done);
		_mm_storeu_si128(out, _mm_or_si128(prim0, _mm_move_epi64(_mm_packs_epi32(bb, bb))));
		_mm_storeu_si128(out + 1, prim1);
		auto *pos = reinterpret_cast<__m128i *>(render_pass.positions + 3 * done);
		_mm_storeu_si128(pos, p[2]);
		_mm_storeu_si128(pos + 1, p[1]);
		_mm_storeu_si128(pos + 2, p[0]);
		auto *attr = reinterpret_cast<uint8_t *>(render_pass.attributes + 3 * done);
		for (int k = 0; k < 3; k++, attr += 24)
		{
			_mm_storeu_si128(reinterpret_cast<__m128i *>(attr), a[2 - k]);
			memcpy(attr + 16, &f[2 - k], 8);
		}
		done++;
	}

	if (done != render_pass.primitive_count)
	{
		render_pass.primitive_count = done;
		render_pass.last_triangle_is_parallelogram_candidate = false;
		render_pass.current_primitive_is_channel_shuffle = false;
	}
	for (uint32_t k = 0; k < count; k++)
	{
		_mm_storeu_si128(reinterpret_cast<__m128i *>(&vertex_queue.pos[k]), p[k]);
		_mm_storeu_si128(reinterpret_cast<__m128i *>(&vertex_queue.attr[k]), a[k]);
		memcpy(reinterpret_cast<uint8_t *>(&vertex_queue.attr[k]) + 16, &f[k], 8);
	}
	vertex_queue.count = count;
	if (i)
	{
		packed_ST(words - 48);
		packed_RGBAQ(words - 32);
	}
	return i;
}
}
