/* deck_fields.h — all that the deck knows (mdj_deck_t), field by field with its name, and all that it answers. The main
 * loop, the screen, BEAT SYNC and the audio thread ask it. So two versions of the deck can be laid side by side after
 * each step (tests/deck_beside.py): as one number when all is the same, and by its name what is not.
 *
 * To be included after dj/mdj_deck.h. A field that is missing here is found when the deck uses it (deck_forgotten) */
#ifndef DECK_FIELDS_H
#define DECK_FIELDS_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef struct {
  const char *name;
  uint32_t at, size, one; /* where it begins, how many bytes it has, and one of its elements */
} deck_field_t;

#define DECK_FIELD(m, first) \
  {#m, (uint32_t)offsetof(mdj_deck_t, m), sizeof(((mdj_deck_t *)0)->m), sizeof(((mdj_deck_t *)0)->first)}
#define ONE(m) DECK_FIELD(m, m)
#define ROW(m) DECK_FIELD(m, m[0])
/* the platter's counts: there are two of these */
#define COUNTS(m)                                                                                            \
  ONE(m.now), ROW(m.t), ROW(m.s), ROW(m.q), ROW(m.c), ONE(m.head), ONE(m.n), ONE(m.blk_end), ONE(m.blk_net), \
      ONE(m.blk_last), ONE(m.k_end), ONE(m.k_head), ONE(m.k_cpt), ONE(m.k_bend), ONE(m.k_ok)

static const deck_field_t DECK_FIELDS[] = {
    /* the clock */
    ONE(clk.src_frames), ONE(clk.rate), ONE(clk.pos), ONE(clk.rate_q32), ONE(clk.pitch_q16), ONE(clk.base_q16),
    ONE(clk.jog_q16), ONE(clk.playing), ONE(clk.ended), ONE(clk.interp), ONE(clk.no_aa), ONE(clk.aa_bank),
    ONE(clk.edge), ONE(clk.edge_in), ONE(clk.edge_at), ONE(clk.stops), ONE(rate), ONE(bpm100),
    /* the cue points */
    ONE(cue), ONE(cue_held), ROW(hot), ROW(hot_out), ROW(hot_rgb), ROW(hot_has_rgb), ROW(mem_in), ROW(mem_out),
    ONE(mem_n), ROW(mem_active), ROW(mem_name), ONE(al_jump_gen), ONE(al_from), ONE(cue_gen), ONE(jump_gen),
    ONE(call_cue),
    /* the loop */
    ONE(loop_in), ONE(loop_out), ONE(loop_cut), ONE(loop_active), ONE(auto_in), ONE(loop_pend), ONE(loop_pend_max),
    ONE(loop_at), ONE(loop_last), ONE(loop_ran), ONE(loop_from), ONE(loop_began), ONE(loop_since), ONE(adjusts),
    ONE(adjust_hand), ONE(adjust_from), ONE(adjust_steps), ONE(adjust_rest), ONE(adjust_idle), ONE(autoloop_i),
    ONE(dip_land), ONE(dip_oz), ONE(dip_gen), ONE(dip_in), ONE(dip_first), ONE(dip_hold), ONE(dip_hlen), ONE(dip_zero),
    ONE(dip_adv), ONE(dip_pre), ROW(dip_v), ROW(raw_last),
    /* SLIP */
    ONE(slip), ONE(slip_pos), ONE(slipping), ONE(slip_paused), ONE(slip_at_play), ONE(slip_pad), ONE(slip_pad_end),
    ONE(pad_sound), ONE(end_stopped), ONE(from_end), ONE(quantize), ONE(quantize_beat),
    /* the platter, SEARCH, the frame search */
    ONE(vinyl), ONE(touched), ONE(jog_vel_q16), ONE(nudge_q16), COUNTS(nudge), ONE(nudge_age), ONE(scan),
    ONE(search_dir), ONE(search_held), ONE(search_step), ONE(bend_q16), ONE(own_timing), ONE(reverse), ONE(rev_asked),
    ONE(rev_end), ONE(coast), ONE(coast_q16), ONE(tb), ONE(tb_q16), ONE(tb_rem), COUNTS(plat), ONE(fol_rem),
    ONE(ticks_per_rev), ONE(platter_rpm_x100), ONE(scratch_model), ONE(sc_tau_us), ONE(sc_tau_max_us), ONE(sc_corr_us),
    ONE(sc_window), ONE(sc_plat), ONE(sc_grab_pos), ONE(sc_est_q16), ONE(sc_vel_q16), ONE(sc_jump_gen), ONE(sc_stalled),
    ONE(pj), ONE(pj_land), ONE(pj_gain), ONE(pj_target), ONE(pj_idle), ONE(pj_gen),
    /* PLAY's and PAUSE's ramp */
    ONE(brake_frames), ONE(start_frames), ONE(vsa_mode), ONE(ramp_q16), ONE(ramp_dir), ONE(ramp_rem),
    /* the stretcher */
    ONE(master_tempo), ONE(key_shift), ONE(key_sync), ONE(kl_ready), ONE(kl_real_end), ONE(went), ROW(kl_run),
    ONE(kl_runs), ONE(kl_idle), ONE(kl.rate), ONE(kl.ovl), ONE(kl.ovl_bits), ONE(kl.bits), ONE(kl.seq), ONE(kl.seek),
    ONE(kl.req), ONE(kl.tempo_q16), ONE(kl.nom_skip_q16), ONE(kl.skip_fract_q16), ONE(kl.maxnorm), ONE(kl.maxnormf_q8),
    ONE(kl.beginning), ONE(kl.in_cap), ONE(kl.in_beg), ONE(kl.in_n), ONE(kl.in_abs), ONE(kl.ob_cap), ONE(kl.ob_beg),
    ONE(kl.ob_n), ONE(kl.spread), ONE(kl.s_done), ONE(kl.s_norm), ONE(kl.s_cap), ONE(kl.have_seq), ONE(kl.seq_len),
    ONE(kl.seq_s), ONE(kl.seq_nom_q16), ONE(kl.seq_tempo_q16), ONE(kl.nseq), ONE(kl.ncand),
    /* the jump that waits */
    ONE(jump_kept_beat), ONE(jump_soft), ONE(lead), ONE(jump.busy), ONE(jump.what), ONE(jump.down), ONE(jump.hand),
    ONE(jump.pad), ONE(jump.put_off), ONE(jump.straight), ONE(jump.beats), ONE(jump.to), ONE(jump.on), ONE(jump.sound),
    ONE(jump.gen), ONE(jump.at), ONE(jump.landed), ONE(jump.left), ONE(jump.drift),
    /* BEAT SYNC */
    ONE(follows), ONE(strayed), ONE(quiet_start), ONE(quiet), ONE(quiet_was),
    /* the stutter in pause */
    ONE(stut), ONE(stut_cue), ONE(stut_run), ONE(stut_rh), ONE(stut_acc), ONE(stut_gap), ONE(stut_gen), ONE(stut_miss),
    ONE(stut_fade), ONE(stut_zero), ONE(stut_out), ONE(kl_stut), ROW(stut_hold), ROW(last_out)};

/* what is left out: places in this computer's memory, and what the clock renders for the stretcher (in the sound soon
 * enough) */
static const deck_field_t DECK_LEFT_OUT[] = {ONE(clk.src), ONE(clk.win), ONE(grid),    ONE(kl.mid), ONE(kl.in),
                                             ONE(kl.ob),   ONE(kl.s_c),  ONE(kl.s_mn), ONE(kl_src)};
#undef ONE
#undef ROW
#undef COUNTS
#define DECK_COUNT(table) (sizeof(table) / sizeof(table)[0])

/* a number of everything that is put in, one thing after the other */
static uint64_t deck_mix(uint64_t sum, uint64_t what) {
  sum = (sum ^ what) * 0x9e3779b97f4a7c15u;
  return sum ^ sum >> 32;
}

static uint64_t deck_mix_bytes(uint64_t sum, const void *from, uint32_t bytes) {
  const uint8_t *at = from;
  for (uint32_t done = 0; done < bytes; done += 8) {
    uint64_t word = 0;
    memcpy(&word, at + done, bytes - done < 8 ? bytes - done : 8);
    sum = deck_mix(sum, word);
  }
  return sum;
}

static uint64_t deck_fields_sum(uint64_t sum, const mdj_deck_t *d) {
  for (uint32_t i = 0; i < DECK_COUNT(DECK_FIELDS); i++)
    sum = deck_mix_bytes(sum, (const uint8_t *)d + DECK_FIELDS[i].at, DECK_FIELDS[i].size);
  return sum;
}

/* the first byte of the deck that holds something and is in neither list, or -1. (A deck begins as zeros, and so what
 * lies between two fields stays zero) */
static int deck_forgotten(const mdj_deck_t *d) {
  static uint8_t known[sizeof(mdj_deck_t)];
  if (!known[DECK_FIELDS[0].at]) {
    for (uint32_t i = 0; i < DECK_COUNT(DECK_FIELDS); i++)
      memset(known + DECK_FIELDS[i].at, 1, DECK_FIELDS[i].size);
    for (uint32_t i = 0; i < DECK_COUNT(DECK_LEFT_OUT); i++)
      memset(known + DECK_LEFT_OUT[i].at, 1, DECK_LEFT_OUT[i].size);
  }
  for (uint32_t i = 0; i < sizeof *d; i++)
    if (!known[i] && ((const uint8_t *)d)[i])
      return (int)i;
  return -1;
}

/* ---------- what it answers ---------- */
enum { DECK_ANSWERS_MOST = 64 };

typedef struct {
  const char *asked[DECK_ANSWERS_MOST];
  int64_t said[DECK_ANSWERS_MOST];
  int n;
} deck_answers_t;

#define ASK(question)                      \
  do {                                     \
    a->asked[a->n] = #question;            \
    a->said[a->n++] = (int64_t)(question); \
  } while (0)

/* (some of the questions take a deck that may be changed, and change nothing: `d` is a copy's) */
static void deck_answers(mdj_deck_t *d, deck_answers_t *a) {
  a->n = 0;
  /* where it is */
  ASK(mdj_pos(d));
  ASK(mdj_deck_heard_pos(d));
  ASK(mdj_deck_shown_pos(d));
  ASK(mdj_deck_heard_fx(d));
  ASK(mdj_deck_stretch_lag(d));
  ASK(mdj_stretch_held_lag(d));
  ASK(mdj_deck_pace(d));
  ASK(mdj_deck_on_stretch(d));
  ASK(mdj_deck_moved(d, 20000));
  ASK(mdj_deck_moved(d, -20000));
  ASK(mdj_slip_beside(d));
  ASK(mdj_ramp_cost(d));
  /* what it does */
  ASK(mdj_deck_still(d));
  ASK(mdj_deck_stopped(d));
  ASK(mdj_deck_back(d));
  ASK(mdj_deck_held(d));
  ASK(mdj_deck_runs(d));
  ASK(mdj_deck_runs_on(d));
  ASK(mdj_deck_by_itself(d));
  ASK(mdj_deck_waits(d));
  ASK(mdj_quiet_aims(d));
  ASK(mdj_quiet_by_key(d));
  ASK(mdj_pj_on(d));
  ASK(mdj_stut_sounds(d));
  ASK(mdj_platter_turns(d));
  ASK(mdj_slip_runs(d));
  /* its loop, and the jump that waits */
  ASK(mdj_deck_loops(d));
  ASK(mdj_loop_end(d));
  ASK(mdj_loop_end_heard(d, mdj_deck_heard_pos(d)));
  ASK(mdj_loop_uneven(d));
  ASK(mdj_loop_shown(d));
  ASK(mdj_loop_runs(d));
  ASK(mdj_reloop_waits(d));
  ASK(mdj_jump_waits(d));
  ASK(mdj_jump_asked(d));
  ASK(mdj_jump_first(d));
  ASK(mdj_hot_waits(d));
  /* the beat, the countdown to the next memory point */
  uint32_t bars = 0, beats = 0;
  ASK(mdj_beatlen_at(d, mdj_pos(d)));
  ASK(mdj_grid_beat_number(&d->grid, mdj_pos(d), d->rate));
  ASK(mdj_mem_countdown(d, &bars, &beats) ? bars * 4 + beats : 0);
}

#undef ASK

static uint64_t deck_answers_sum(uint64_t sum, const deck_answers_t *a) {
  return deck_mix_bytes(sum, a->said, (uint32_t)a->n * 8);
}
#endif
