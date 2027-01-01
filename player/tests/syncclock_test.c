/* syncclock_test — BEAT SYNC between two units, on the units' own slow clocks (FINDINGS Addendum 100).
 *
 * Both units run the player's own code against modelled hardware (tests/two_units.h), and what each DAC plays is known,
 * so what a DJ would hear is measured, not what the player believes. The parts, each a name:
 *   sums      the player's own sums on the slow clock: where the DAC is, how long until a change is heard, when a beat
 *             is heard
 *   reading   both sides of the phase comparison come from one reading of the clock
 *   cable     a master's beat was when its packet arrived: nothing is taken off for the cable
 *   master    the master's beat packets leave when its beats are heard
 *   posts     beats the main loop never posted, for it was away just then, are counted; another track, a pause, a jump
 *             and SLIP's return are none
 *   thread    the beat thread's priority, granted, refused or given up, is said in the log, once
 *   times     every time the sync is given is a true one: a long session, a master that falls silent
 *   roles     ... and the handoffs of MASTER two minutes in, asked for by hand, by a mixer, and by SYNC with nobody
 *             master
 *   right     one unit's kernel clock is right although its kernel is the slow one's: it finds out, and both ways round
 *             it follows
 *   log       the clock's line in the log
 *   steady    a steady master of three kinds (this player, a unit before it, a CDJ) at five tempos: the follower's
 *             tempo stands still
 *   moves     the master is nudged, bent, its fader moved: how far the follower is off and when it is back; it jumps:
 *             an even slide, in after 2.0 s whatever the size (a CDJ's: Addendum 107 §2)
 *   lost      packets lost, two seconds of silence: nothing is heard
 *   skip      SYNC pressed while both play: on the beat before the next one is heard (more of it: syncdeck_test)
 *   stop      the master stops and starts again off the beat it had: its next beat counts, not the old ones
 *   line      the ten-second line: its figures with each kind of master, and what it says when a unit's clock is wrong
 *
 *   syncclock_test WORK_DIR          every part (the player's log goes to WORK_DIR/syncclock.log)
 *   syncclock_test WORK_DIR PART     one of them ("moves 40": over 40 runs a move, not 4)
 * It prints a line a check; the exit code is 1 when one fails. */
#include "two_units.h"

/* tracks whose beats are whole milliseconds, as rekordbox writes them: the grid is then the music, and a beat has one
 * true time */
static tu_cfg_t whole_ms(void) {
  tu_cfg_t c = tu_defaults();
  c.bpm[0] = 120;
  c.bpm[1] = 125;
  return c;
}

/* ---------- sums: the player's own functions against the truth, at 3,000 moments of a session (the master's: its tempo
 * stands still) ---------- */
typedef struct {
  int64_t due, idx, beat_us, loop_us, heard;
  int found;
} next_t;

/* the player's next beat at this moment, its bookkeeping put back as it was */
static next_t next_beat(tu_unit_t *u, int64_t now) {
  app_t *a = u->a;
  uint8_t pkt[MDJ_PLNET_BEATMAX];
  next_t n;
  __typeof__(a->net.bt) keep = a->net.bt;
  memset(&n, 0, sizeof n);
  n.found = app_pl_next_beat(a, &u->deck, now, pkt, &n.due, &n.idx, &n.beat_us, &n.loop_us, &n.heard) > 0;
  a->net.bt = keep;
  return n;
}

/* when source frame `frame` is heard, true us, from what the DAC plays now (a steady deck) */
static double heard_at(const tu_unit_t *u, double frame) {
  double now_frame = 0, speed = 0;
  if (!tu_at_dac(u, u->t, &now_frame, &speed))
    return -1;
  return u->t + (frame - now_frame) / speed;
}

static void part_sums(void) {
  tu_cfg_t c = whole_ms();
  tu_begin(&c);
  tu_unit_t *u = &TU[0];
  double dac = 0, lead = 0, due = 0, beat = 0, heard = 0, raw = 0;
  int beats = 0, passed = 0;
  for (int i = 0; i < 3000; i++) {
    tu_run(20 + i * 0.0137);
    tu_cur = u;
    int64_t now = mdj_now_us();
    double frame = 0, speed = 0;
    if (!tu_at_dac(u, u->t, &frame, &speed))
      continue;
    dac = fmax(dac, fabs((double)app_dac_pos_at(u->a, &u->deck, now) - frame));
    /* a change made now is in the period rendered next */
    double render_at = (double)(u->playing + TU_PERIODS + 1) * u->period_us;
    lead = fmax(lead, fabs((double)app_out_lead_at(u->a, now) - (render_at - u->t) / u->frame_us));
    next_t n = next_beat(u, now);
    if (!n.found)
      continue;
    beats++;
    double at = heard_at(u, u->deck.grid.b[n.idx - 1].frame);
    due = fmax(due, fabs((double)(n.due - tu_kernel_us(u, at))));
    raw = fmax(raw, fabs((at - u->t) * (1 - u->runs)));
    beat = fmax(beat, fabs((double)n.beat_us - 60e6 / c.bpm[0] * u->runs));
    /* a beat posted, and passed by the clock's estimate: when it was heard */
    u->a->net.bt.due_us = 1;
    u->a->net.bt.idx = n.idx - 1;
    u->a->net.bt.gen = u->a->dk.load_gen;
    u->a->net.bt.pframe = u->deck.grid.b[n.idx - 2].frame;
    n = next_beat(u, now);
    if (n.heard != INT64_MIN) {
      passed++;
      heard = fmax(heard, fabs((double)(n.heard - tu_kernel_us(u, heard_at(u, u->a->net.bt.pframe)))));
    }
    u->a->net.bt.due_us = 0;
  }
  CHECK(dac <= 4, "where the DAC is: within %.1f source frames at any moment (its place is known every 5.8 ms)", dac);
  CHECK(lead <= 4, "how long until a change is heard: within %.1f frames", lead);
  CHECK(
      beats > 2900 && due < 100,
      "when the next beat is heard, up to a beat ahead: within %.0f us (at 44,100 frames a kernel second: up to %.0f)",
      due, raw);
  CHECK(beat < 30, "a beat's length in kernel time: within %.0f us", beat);
  CHECK(passed > 2900 && heard < 100, "when the beat before it was heard: within %.0f us", heard);
  /* a loop of two beats, and the trim */
  tu_cur = u;
  int64_t now = mdj_now_us();
  int at_beat = (int)(u->deck.clk.pos / 4294967296.0 / u->beat_frames);
  next_t plain = next_beat(u, now);
  u->a->cfg.set.sync_trim_us = 20000;
  next_t trimmed = next_beat(u, now);
  u->a->cfg.set.sync_trim_us = 0;
  CHECK(plain.found && llabs(trimmed.due - plain.due - 19531) <= 1,
        "sync_trim_us=20000, a true time: 19,531 us of the kernel's (%lld)", (long long)(trimmed.due - plain.due));
  u->deck.loop_in = u->deck.grid.b[at_beat - 1].frame;
  u->deck.loop_out = u->deck.grid.b[at_beat + 1].frame;
  u->deck.loop_active = 1;
  next_t looped = next_beat(u, now);
  double want = 2 * 60e6 / c.bpm[0] * u->runs;
  CHECK(looped.found && fabs((double)looped.loop_us - want) < 60, "a loop of two beats: %.2f ms of kernel time (%.2f)",
        (double)looped.loop_us / 1000, want / 1000);
  tu_end();
}

/* ---------- reading: a pass that took in packets sees the same error as the next one, 2 ms on ---------- */
static double rd_err_ms, rd_at, rd_worst_ms;
static uint64_t rd_read;
static int rd_had_packet, rd_n;

static void look_reading(tu_unit_t *u) {
  if (u->id != 1)
    return;
  double err_ms = u->a->net.sync.err_q16 / 65536.0 * 60000 / tu_c.bpm[0];
  int soon = u->t - rd_at < 4000; /* (a drawing pass in between: the deck has moved on) */
  if (rd_had_packet && tu_nread == rd_read && soon) {
    rd_worst_ms = fmax(rd_worst_ms, fabs(err_ms - rd_err_ms));
    rd_n++;
  }
  rd_had_packet = tu_nread != rd_read;
  rd_read = tu_nread;
  rd_err_ms = err_ms;
  rd_at = u->t;
}

static void part_reading(void) {
  tu_cfg_t c = whole_ms(); /* (else the follower's own grid steps by up to half a millisecond at its beats) */
  tu_begin(&c);
  tu_run(20);
  rd_had_packet = 0;
  rd_n = 0;
  rd_worst_ms = 0;
  rd_read = tu_nread;
  tu_after_pass = look_reading;
  tu_run(80);
  tu_after_pass = 0;
  CHECK(rd_n > 400 && rd_worst_ms < 0.12,
        "%d passes that read packets (0.3 ms each): the error they saw is the next pass's within %.2f ms", rd_n,
        rd_worst_ms);
  tu_end();
}

/* ---------- cable: where the follower puts the master's beat ---------- */
static int cb_n, cb_off;
static int64_t cb_most;

static void look_cable(tu_unit_t *u) {
  static int64_t seen;
  if (u->id != 1 || tu_beat_stamp[1] == seen)
    return;
  seen = tu_beat_stamp[1];
  mdj_peer_t *m = mdj_sync_master_peer(&u->a->net.sync);
  int64_t off = m ? m->clk.packet_us - app_true_us(u->a, seen) : INT64_MAX / 2;
  cb_n++;
  if (off)
    cb_off++;
  if (llabs(off) > llabs(cb_most))
    cb_most = off;
}

static void part_cable(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(20);
  cb_n = cb_off = 0;
  cb_most = 0;
  tu_after_pass = look_cable;
  tu_run(80);
  tu_after_pass = 0;
  CHECK(
      cb_n > 130 && !cb_off,
      "%d beats, each where its packet's stamp says (%d moved, by %lld us at most): nothing is taken off for the cable",
      cb_n, cb_off, (long long)cb_most);
  tu_end();
}

/* ---------- master: its packets against its music ---------- */
static void part_master(void) {
  tu_cfg_t c = whole_ms();
  tu_begin(&c);
  tu_run(300);
  double half = tu_packets_late(0.5), most = tu_packets_late(1.0), least = tu_packets_late(0.0);
  const tu_unit_t *u = &TU[0];
  double held = 100.0 * u->a->net.bt.held / (double)u->beats_sent;
  CHECK(u->beats_sent > 560 && half < 0.25 && half > 0 && most < 1.8 && least > -0.1,
        "%llu beat packets: %.2f ms after the beat is heard at the middle, %.2f to %.2f",
        (unsigned long long)u->beats_sent, half, least, most);
  CHECK(held < 1, "beats the estimate had passed before they were due: %.1f %% (A63 on its raw clock: 12 to 14)", held);
  tu_end();
}

/* ---------- posts ---------- */
/* the master's main loop is away for 70 ms, from 60 ms before one of its beats, whenever this is above 0 */
static int ps_holds;

static void look_hold(tu_unit_t *u) {
  if (u->id != 0 || !ps_holds)
    return;
  double frame = 0, speed = 0;
  if (!tu_at_dac(u, u->t, &frame, &speed) || speed <= 0)
    return;
  double to_beat = (ceil(frame / u->beat_frames) * u->beat_frames - frame) / speed;
  if (to_beat < 55000 || to_beat > 60000)
    return;
  ps_holds--;
  tu_spend(u, 70000);
}

static uint32_t missed_after(double seconds) {
  tu_run(tu_now / 1e6 + seconds);
  return TU[0].a->net.bn.missed;
}

static void part_posts(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_unit_t *u = &TU[0];
  uint32_t none = missed_after(60);
  tu_after_pass = look_hold;
  ps_holds = 10;
  uint32_t ten = missed_after(30);
  tu_after_pass = 0;
  CHECK(none == 0 && ten == 10 && !ps_holds,
        "a minute of play: %u beats never posted; the main loop away before ten beats: %u more", none, ten - none);
  long at = ftell(stderr);
  tu_run(tu_now / 1e6 + 65);
  CHECK(log_count(at, "prolink: player 1:", "never posted 10") == 1, "the minute's line says so");
  /* another track, four beats later at its beat four further on */
  double beat_at = floor((double)u->deck.clk.pos / 4294967296.0 / u->beat_frames);
  u->deck.clk.playing = 0;
  tu_run(tu_now / 1e6 + 4 * 60 / c.bpm[0]);
  tu_put_track(u, c.bpm[0], beat_at + 4.5);
  u->deck.clk.playing = 1;
  uint32_t loaded = missed_after(3);
  /* four beats forward by hand, in no time */
  mdj_clock_seek(&u->deck.clk, (uint32_t)((double)u->deck.clk.pos / 4294967296.0 + 4 * u->beat_frames));
  uint32_t turned = missed_after(3);
  tu_jump(0, 8);
  uint32_t jumped = missed_after(3);
  u->deck.clk.playing = 0;
  uint32_t paused = missed_after(4 * 60 / c.bpm[0]);
  u->deck.clk.playing = 1;
  paused += missed_after(3);
  /* SLIP's return from a scratch of eight beats: the deck goes on where it would have been */
  u->deck.clk.playing = 0;
  tu_run(tu_now / 1e6 + 8 * 60 / c.bpm[0]);
  u->deck.clk.playing = 1;
  tu_jump(0, 8);
  uint32_t slipped = missed_after(3);
  CHECK(loaded == 10 && turned == 10 && jumped == 10 && paused == 20 && slipped == 10,
        "another track, the platter turned on, a jump, a pause, SLIP's return: none more (%u, %u, %u, %u, %u)", loaded,
        turned, jumped, paused - 10, slipped);
  tu_end();
}

/* ---------- thread ---------- */
static void part_thread(void) {
  static const struct {
    int32_t rt;
    const char *says;
  } A[3] = {
      {1, "the beat thread runs before the main loop (SCHED_FIFO 45)"},
      {-EPERM, "the beat thread: SCHED_FIFO 45 refused (Operation not permitted): an ordinary thread"},
      {0, "beat thread"},
  };

  tu_cfg_t c = tu_defaults();
  for (int i = 0; i < 3; i++) {
    long at = ftell(stderr);
    tu_start(&c);
    MDJ_STORE(TU[0].a->net.pln.rt, A[i].rt);
    tu_run(20);
    int said = log_count(at, "prolink: the beat thread", A[i].says);
    int all = log_count(at, "prolink: the beat thread", "");
    if (A[i].rt)
      CHECK(said == 1 && all == 1, "%s: said once (%d)", A[i].rt == 1 ? "granted" : "refused", said);
    else
      CHECK(!all, "coarse timers, not asked: nothing to say (%d)", all);
    if (A[i].rt != 1)
      continue;
    MDJ_STORE(TU[0].a->net.pln.gave_up, 1);
    tu_run(40);
    said = log_count(at, "prolink: the beat thread's waits do not wait", "an ordinary thread again");
    CHECK(said == 1, "and that it gave it up: once (%d)", said);
  }
  tu_end();
}

/* ---------- times ---------- */
static double tm_took_at;

static void look_taken(tu_unit_t *u) {
  if (u->id == 1 && tm_took_at < 0 && u->a->net.sync.master)
    tm_took_at = u->t / 1e6;
}

static void part_times(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(600); /* the two clocks are 14 s apart by now */
  const mdj_sync_t *s = &TU[1].a->net.sync;
  tu_fig_t f = tu_figures(500, 600);
  int follows = s->sync && !s->master && s->npeer == 1;
  CHECK(follows && f.beats > 200 && fabs(f.mean_ms) < 3 && f.rms_ms < 1,
        "ten minutes on: still following, the beat %+.1f ms from the master's, %.2f ms rms about that", f.mean_ms,
        f.rms_ms);
  tm_took_at = -1;
  tu_silence(100);
  tu_after_pass = look_taken;
  tu_run(612);
  tu_after_pass = 0;
  double after = tm_took_at - 600;
  CHECK(after > 7.7 && after < 8.3,
        "the master falls silent: MASTER is taken after %.2f true seconds (its last status 8 s old)", after);
  tu_end();
}

/* ---------- roles ---------- */
static void part_roles(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(130); /* raw and true time are 3 s apart: more than any of the sync's time limits of 2 s */
  mdj_sync_t *s0 = &TU[0].a->net.sync, *s1 = &TU[1].a->net.sync;
  tu_key(1, K_MASTER);
  tu_run(131);
  CHECK(
      s1->master && !s0->master && s1->handovers == 0,
      "MASTER on the follower: asked for, given, taken within a second (master %d and %d, handovers not asked for %d)",
      s0->master, s1->master, s1->handovers);
  uint8_t o[64];
  int len = mdj_pl_enc_sync_ctl(o, "DJM-2000nexus", 0x21, MDJ_PL_SYNC_MASTER);
  tu_put(0, 1, o, len, tu_now, 0);
  tu_run(132);
  CHECK(s0->master && !s1->master && s0->handovers == 0,
        "a mixer tells the other to become master: the same (master %d and %d, %d)", s0->master, s1->master,
        s0->handovers);
  tu_key(1, K_SYNC); /* off: it was kept through being master */
  tu_run(132.5);
  tu_key(0, K_MASTER); /* released: nobody is master */
  tu_run(133);
  int before = tu_kind[1][MDJ_PL_SYNCCTL];
  tu_key(1, K_SYNC);
  CHECK(!s0->master && !s1->master && s1->elect_num == 1,
        "SYNC with nobody master asks the other to be it (asked player %d)", s1->elect_num);
  tu_run(134);
  int asked = tu_kind[1][MDJ_PL_SYNCCTL] - before;
  CHECK(s0->master && s1->sync && !s1->master && asked == 1, "which it is within the second, asked once (%d)", asked);
  tu_end();
}

/* ---------- right ---------- */
static void part_right(void) {
  for (int right = 0; right < 2; right++) {
    tu_cfg_t c = tu_defaults();
    c.runs[right] = 1.0;
    tu_begin(&c);
    tu_run(200);
    int32_t own = TU[right].a->net.tclk.loss, other = TU[1 - right].a->net.tclk.loss;
    tu_fig_t f = tu_figures(100, 200);
    CHECK(own == 0 && other == MDJ_TCLK_UNIT,
          "%s clock is right, taken for the slow one at the start: measured, no loss (the other's stays 1.024)",
          right ? "the follower's" : "the master's");
    CHECK(fabs(f.mean_ms) < 3 && f.rms_ms < 1 && f.beats > 200,
          "... and it is followed as any other (%+.1f ms, %.1f rms)", f.mean_ms, f.rms_ms);
    tu_end();
  }
}

/* ---------- log ---------- */
static void part_log(void) {
  long from = ftell(stderr);
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(215);
  tu_end();
  FILE *f = log_from(from);
  int lines = 0, good = 0, minute = 0;
  char line[1000];
  while (fgets(line, sizeof line, f)) {
    double use, measured;
    int secs;
    if (strncmp(line, "clock: ", 7))
      continue;
    lines++;
    if (sscanf(line, "clock: %lf true seconds a kernel second (measured %lf over %d s)", &use, &measured, &secs) != 3)
      continue;
    if (use == 1.0240 && fabs(measured - 1.024) < 0.0003)
      good++;
    if (secs >= 60 && secs <= 65)
      minute++;
  }
  fclose(f);
  CHECK(lines == 8 && good == lines,
        "two units, 215 s: %d lines \"clock: 1.0240 true seconds a kernel second (measured ...)\", %d of them right",
        lines, good);
  CHECK(minute == 6, "each unit's first after its first window, then one a minute, over that minute (%d)", minute);
}

/* ---------- steady ---------- */
static void part_steady(void) {
  static const struct {
    int master, late;
    const char *who;
    double sweep, worst;
  } K[3] = {
      {TU_6L, LATE_REALTIME, "this player", 0.06, 0.10},
      {TU_A63, LATE_ORDINARY, "a unit up to A63", 0.06, 0.25},
      {TU_CDJ, LATE_CDJ, "a CDJ-2000nexus, by its captures", 0.10, 0.20},
  };

  static const double BPM[5][2] = {{90, 93}, {118, 120}, {128, 122}, {144, 142}, {174, 174}};
  for (int k = 0; k < 3; k++) {
    double sweep = 0, worst = 0, rms = 0, mean = 0;
    /* (a master just heard is taken for a rough one: not one of them is known for punctual yet at 12 s) */
    int known = 0;
    for (int i = 0; i < 5; i++) {
      tu_cfg_t c = tu_defaults();
      c.master = K[k].master;
      c.late = K[k].late;
      c.bpm[0] = BPM[i][0];
      c.bpm[1] = BPM[i][1];
      c.seed = (uint64_t)i + 1;
      tu_begin(&c);
      tu_run(12);
      mdj_peer_t *m = mdj_sync_master_peer(&TU[1].a->net.sync);
      if (!m || !mdj_bc_is_rough(&m->clk))
        known++;
      tu_run(150);
      tu_fig_t f = tu_figures(30, 150);
      sweep = fmax(sweep, f.sweep);
      worst = fmax(worst, f.worst_sweep);
      rms = fmax(rms, f.rms_ms);
      if (fabs(f.mean_ms) > fabs(mean))
        mean = f.mean_ms;
      tu_end();
    }
    CHECK(
        !known && sweep < K[k].sweep && worst < K[k].worst && rms < 0.3 && fabs(mean) < 3,
        "%s as master, 90 to 174 BPM: our tempo sweeps %.3f %% in ten seconds, %.3f at worst (A63: 1.3 and 2.2); our beat %.2f ms rms about its place, that %+.1f ms from the master's",
        K[k].who, sweep, worst, rms, mean);
  }
}

/* ---------- moves ---------- */
static int mv_runs = 4;

enum { MV_BEND, MV_FADER, MV_JUMP };

typedef struct {
  const char *what;
  int how;
  double much, seconds, largest_ms, back_s;
} move_t;

/* the bounds: a quarter above the design's figures (FINDINGS Addendum 100 §7's table), at least 1 ms and 0.5 s above */
static const move_t MOVE[] = {
    {"nudged by +10 ms", MV_BEND, 0.025, 0.4, 10.7, 1.1},
    {"nudged by -10 ms", MV_BEND, -0.025, 0.4, 12.9, 1.7},
    {"bent by +0.5 % for 4 s", MV_BEND, 0.005, 4, 6.2, 4.6},
    {"bent by -0.5 % for 4 s", MV_BEND, -0.005, 4, 9.5, 5.4},
    {"bent by +1 % for 3 s", MV_BEND, 0.01, 3, 9.9, 3.9},
    {"bent by -2 % for 1 s", MV_BEND, -0.02, 1, 22.5, 2.4},
    {"its fader +6 % in 3 s", MV_FADER, 1.06, 3, 4.1, 0.5},
    {"its fader +2 % in 20 s", MV_FADER, 1.02, 20, 2.0, 0.5},
    {"its fader -8 % at once", MV_FADER, 0.92, 0.05, 13.3, 1.5},
    /* (2.0 s from the packet that confirms it, two beats at most after the jump) */
    {"it jumps by 0.1 beat", MV_JUMP, 0.1, 0, 45, 3.0},
    {"it jumps by 0.25 beat", MV_JUMP, 0.25, 0, 110, 3.0},
    {"it jumps by half a beat", MV_JUMP, 0.5, 0, 215, 3.0},
};

static void do_move(const move_t *m) {
  if (m->how == MV_BEND)
    tu_bend(0, m->much, m->seconds);
  else if (m->how == MV_FADER)
    tu_fader(0, m->much, m->seconds);
  else
    tu_jump(0, m->much);
}

/* one run: how far off its own steady place the follower gets after the move, ms, and when it was last more than 5 ms
 * off, s */
static void one_move(const move_t *m, uint64_t seed, double *largest, double *back) {
  tu_cfg_t c = tu_defaults();
  c.seed = seed;
  tu_begin(&c);
  double at = 45 + late_chance(seed, 1, 0) * 60 / c.bpm[0]; /* (this master is known for a punctual one by then) */
  tu_run(at);
  double place = tu_figures(30, at).mean_ms;
  do_move(m);
  tu_run(at + m->seconds + 30);
  *largest = *back = 0;
  for (int i = 0; i < tu_nbeats; i++) {
    double t = tu_beats[i].t - at, off = fabs(tu_beats[i].err_ms - place);
    if (t < 0.03)
      continue;
    if (off > *largest)
      *largest = off;
    if (off > 5)
      *back = t;
  }
  tu_end();
}

/* the most the follower's tempo is off the match from `from` to `to`, %. (Behind a master that keeps its tempo: its
 * correction, heard) */
static double most_pulled(double from, double to) {
  double most = 0;
  for (int i = 0; i < tu_ntempos; i++)
    if (tu_tempos[i].t >= from && tu_tempos[i].t < to)
      most = fmax(most, fabs((double)tu_tempos[i].off));
  return most;
}

/* the most the follower's own tempo was off the match, %. (With MASTER TEMPO the tempo heard is known to whole frames
 * only) */
static double most_bent;

static void look_bend(tu_unit_t *u) {
  const mdj_sync_t *s = &u->a->net.sync;
  if (u->id == 1 && s->target_q16)
    most_bent = fmax(most_bent, fabs((double)u->deck.clk.pitch_q16 / s->target_q16 - 1) * 100);
}

/* A jump of the master in the middle of the mix, long after any PLAY of ours: an even bend, in after 2.0 s whatever the
 * size, from the packet that confirms it on. Behind each kind of master, at three tempos */
typedef struct {
  double bpm[2], jump;
  int master, late, keylock;
  const char *who;
} jump_t;

static void jump_slides(void) {
  static const jump_t J[] = {
      {{144, 142}, 0.1, TU_6L, LATE_REALTIME, 0, "this player"},
      {{144, 142}, 0.25, TU_6L, LATE_REALTIME, 0, "this player"},
      {{144, 142}, 0.45, TU_6L, LATE_REALTIME, 0, "this player"},
      {{80, 84}, 0.25, TU_6L, LATE_REALTIME, 0, "this player"},
      {{174, 170}, 0.48, TU_6L, LATE_REALTIME, 0, "this player"},
      {{126, 124}, 0.3, TU_6L, LATE_REALTIME, 1, "this player, MASTER TEMPO on our deck,"},
      {{126, 124}, 0.25, TU_A63, LATE_ORDINARY, 0, "a unit up to A63"},
      {{126, 124}, 0.45, TU_CDJ, LATE_CDJ, 0, "a CDJ-2000nexus, by its captures"},
  };
  for (size_t i = 0; i < sizeof J / sizeof J[0]; i++) {
    double least = 1e9, most = 0, pulled = 0, gentle = 1e9;
    const double beat_ms = 60000 / J[i].bpm[0], even = J[i].jump * beat_ms / 2000 * 100; /* %: gone in two seconds */
    for (uint64_t k = 0; k < 4; k++) {
      tu_cfg_t c = tu_defaults();
      c.seed = k + 21;
      c.bpm[0] = J[i].bpm[0];
      c.bpm[1] = J[i].bpm[1];
      c.master = J[i].master;
      c.late = J[i].late;
      c.keylock = J[i].keylock;
      tu_begin(&c);
      double at = 45 + 0.1 * (double)k;
      tu_run(at);
      most_bent = 0;
      tu_after_pass = look_bend;
      tu_jump(0, k % 2 ? J[i].jump : -J[i].jump);
      while (TU[1].a->net.sync.slide_end_us <= app_true_us(TU[1].a, tu_kernel_us(&TU[1], TU[1].t)) &&
             tu_now / 1e6 < at + 4)
        tu_run(tu_now / 1e6 + 0.005);
      double began = tu_now / 1e6;
      tu_run(began + 4.5);
      double last = tu_gave(began, began + 4.4, 0).out;
      tu_run(at + 12);
      tu_after_pass = 0;
      least = fmin(least, last);
      most = fmax(most, last);
      double p = J[i].keylock ? most_bent : most_pulled(at + 0.1, at + 12);
      pulled = fmax(pulled, p);
      gentle = fmin(gentle, p);
      tu_end();
    }
    /* (within 5 ms a little before its end; and what is sent now is heard a buffer later) */
    const double in = 2.03 - 5 / (J[i].jump * beat_ms) * 2;
    CHECK(
        least > in - 0.06 && most < in + 0.06 && pulled < even * 1.05 + 0.5 && gentle > even * 0.9,
        "%s at %.0f BPM jumps by %.2f beat, long after our PLAY: once a second packet has told of it our deck is within 5 ms after %.2f to %.2f s, by an even bend of %.2f %% (%.2f)",
        J[i].who, J[i].bpm[0], J[i].jump, least, most, pulled, even);
  }
}

static void part_moves(void) {
  static double largest[400], back[400];
  for (size_t i = 0; i < sizeof MOVE / sizeof MOVE[0]; i++) {
    const move_t *m = &MOVE[i];
    for (int k = 0; k < mv_runs; k++)
      one_move(m, (uint64_t)k + 11, &largest[k], &back[k]);
    double l = tu_share(largest, mv_runs, 0.5), b = tu_share(back, mv_runs, 0.5);
    CHECK(l < m->largest_ms && b < m->back_s,
          "%s: at most %.1f ms off (bound %.1f), back within 5 ms after %.1f s (%.1f)", m->what, l, m->largest_ms, b,
          m->back_s);
  }
  jump_slides();
}

/* ---------- lost ---------- */
static void part_lost(void) {
  static const struct {
    const char *what;
    double lost, silence;
  } L[3] = {
      {"one packet in five lost", 0.2, 0},
      {"two seconds of silence", 0.008, 2},
      {"six seconds of silence", 0.008, 6},
  };

  for (int i = 0; i < 3; i++) {
    tu_cfg_t c = tu_defaults();
    c.lost = L[i].lost;
    tu_begin(&c);
    tu_run(40);
    double place = tu_figures(20, 40).mean_ms;
    if (L[i].silence > 0)
      tu_silence(L[i].silence);
    tu_run(100);
    tu_fig_t f = tu_figures(40, 100);
    double most = fmax(f.most_ms - place, place - f.least_ms);
    CHECK(f.beats > 140 && most < 1 && f.worst_sweep < 0.1 && TU[1].a->net.sync.sync,
          "%s: at most %.2f ms off its place, its tempo sweeps %.3f %%", L[i].what, most, f.worst_sweep);
    tu_end();
  }
}

/* ---------- skip ---------- */
/* when the follower was last more than 5 ms off its place after true time `from`, s from then on */
static double last_off(double from, double to) {
  double place = tu_figures(to - 10, to).mean_ms, last = 0;
  for (int i = 0; i < tu_nbeats; i++)
    if (tu_beats[i].t >= from && tu_beats[i].t < to && fabs(tu_beats[i].err_ms - place) > 5)
      last = tu_beats[i].t - from;
  return last;
}

static void part_skip(void) {
  static const double OFF[4] = {0.25, -0.25, 0.45, -0.45};
  for (int i = 0; i < 4; i++) {
    double last = 0;
    for (uint64_t k = 0; k < 4; k++) {
      tu_cfg_t c = tu_defaults();
      c.off_beat = OFF[i];
      c.seed = k + 1;
      tu_begin(&c);
      tu_run(30);
      last = fmax(last, last_off(7, 30));
      tu_end();
    }
    CHECK(
        last < 0.09,
        "SYNC with the deck %+.2f beat off: every beat heard later than 0.09 s after it is on the master's (%.2f; DECISIONS Q309)",
        OFF[i], last);
  }
}

/* ---------- stop ---------- */
static void part_stop(void) {
  tu_cfg_t c = tu_defaults();
  tu_begin(&c);
  tu_run(40);
  mdj_sync_t *s = &TU[1].a->net.sync;
  mdj_peer_t *m = mdj_sync_master_peer(s);
  int rough = m ? m->clk.rough : -1;
  TU[1].deck.clk.playing = 0; /* (stopped too: a playing one would take MASTER) */
  tu_run(41);
  TU[0].deck.clk.playing = 0;
  tu_run(42.1);
  m = mdj_sync_master_peer(s);
  int none = m && !mdj_bc_runs(&m->clk) && mdj_sync_phase_err(s, 0, app_true_now(TU[1].a)) == MDJ_SYNC_NOERR;
  tu_jump(0, 0.3);
  TU[0].deck.clk.playing = 1;
  tu_run(43.0);
  m = mdj_sync_master_peer(s);
  int two = m && mdj_bc_runs(&m->clk) && m->clk.n >= 1 && m->clk.n <= 3;
  CHECK(none, "the master stops: no clock of its beat, nothing to compare with");
  CHECK(two && m->clk.rough <= rough + 1,
        "it starts again elsewhere: a new clock from its first beat on (%d packets in it), its roughness kept (%d, %d)",
        m ? m->clk.n : -1, rough, m ? m->clk.rough : -1);
  tu_end();
}

/* ---------- line ---------- */
typedef struct {
  int packets, missed, late[6], over, moved, jumped, rough;
  double early, latest, length, least, most, rms, clo, chi, match;
  char kind[12];
} line_t;

/* the last ten-second line since `at`; how many there were */
static int last_line(long at, line_t *l) {
  char text[1000];
  int n = 0;
  FILE *f = log_from(at);
  while (fgets(text, sizeof text, f)) {
    char *p = strstr(text, "), 10 s: ");
    if (strncmp(text, "sync: following player 1 (", 26) || !p)
      continue;
    int got = sscanf(
        p,
        "), 10 s: %d packets, %d beat(s) missed; against our clock of its beat %d over 0.5 ms early, %d within 0.5, %d to 1, %d to 2, %d to 5, %d later (%lf..%lf ms); "
        "its beats %lf %% off the stated length (over %d); the clock moved %d, jumped %d, the master %11s (%d); our beat against the clock %lf..%lf ms, rms %lf; the correction %lf..%lf %%, the match %lf %%",
        &l->packets, &l->missed, &l->late[0], &l->late[1], &l->late[2], &l->late[3], &l->late[4], &l->late[5],
        &l->early, &l->latest, &l->length, &l->over, &l->moved, &l->jumped, l->kind, &l->rough, &l->least, &l->most,
        &l->rms, &l->clo, &l->chi, &l->match);
    n += got == 22;
  }
  fclose(f);
  return n;
}

static void part_line(void) {
  static const struct {
    int master, late;
    const char *who, *kind;
  } K[3] = {
      {TU_6L, LATE_REALTIME, "this player", "punctual"},
      {TU_A63, LATE_ORDINARY, "a unit up to A63", "rough"},
      {TU_CDJ, LATE_CDJ, "a CDJ", 0},
  };

  int measured = 0;
  for (int k = 0; k < 3; k++) {
    line_t l;
    long at = ftell(stderr);
    tu_cfg_t c = tu_defaults();
    c.master = K[k].master;
    c.late = K[k].late;
    c.lost = 0;
    tu_begin(&c);
    tu_run(98);
    tu_end();
    int n = last_line(at, &l), sum = 0;
    for (int i = 0; i < 6; i++)
      sum += l.late[i];
    int counted =
        n == 9 && (l.packets == 24 || l.packets == 23 || l.packets == 25) && !l.missed && sum == l.packets && !l.jumped;
    int kind = !K[k].kind || !strcmp(l.kind, K[k].kind);
    int punctual =
        k != 0 || (l.late[0] + l.late[1] + l.late[2] >= l.packets * 8 / 10 && !l.late[4] && !l.late[5] && !l.moved);
    CHECK(
        counted && kind && punctual && fabs(l.length) < (k == 0 ? 0.01 : 0.06) &&
            fabs(l.match - 100 * (144.0 / 142 - 1)) < 0.02 && l.clo > -0.1 && l.chi < 0.1,
        "%s: %d lines, the last: %d packets, %d/%d/%d/%d/%d/%d, its beats %+.3f %% off, %s (%d), our beat %.2f ms rms, the correction %+.2f..%+.2f %%, the match %+.2f %%",
        K[k].who, n, l.packets, l.late[0], l.late[1], l.late[2], l.late[3], l.late[4], l.late[5], l.length, l.kind,
        l.rough, l.rms, l.clo, l.chi, l.match);
    measured += l.rms > 0.02 && l.most > l.least && l.chi > l.clo;
  }
  CHECK(measured == 3, "our beat and the correction are measured in each (%d of 3)", measured);
  /* the follower's clock as A63 had it: the raw kernel's. The line shows it at a glance */
  line_t l;
  long at = ftell(stderr);
  tu_cfg_t c = tu_defaults();
  tu_start(&c);
  mdj_tclk_init(&TU[1].a->net.tclk, 0, 0);
  TU[1].a->net.tclk.looked_us = INT64_MAX / 2;
  tu_run(5);
  TU[0].deck.clk.playing = TU[1].deck.clk.playing = 1;
  tu_run(6);
  tu_key(0, K_MASTER);
  tu_run(7);
  tu_key(1, K_SYNC);
  tu_run(60);
  tu_end();
  int n = last_line(at, &l);
  CHECK(
      n >= 4 && fabs(l.length + 2.344) < 0.05,
      "a unit that goes by the kernel's clock: \"its beats %+.3f %% off the stated length\" (32,000 / 32,768 is -2.344)",
      l.length);
}

static const tu_part_t PART[] = {
    {"sums", part_sums},   {"reading", part_reading}, {"cable", part_cable},   {"master", part_master},
    {"posts", part_posts}, {"thread", part_thread},   {"times", part_times},   {"roles", part_roles},
    {"right", part_right}, {"log", part_log},         {"steady", part_steady}, {"moves", part_moves},
    {"lost", part_lost},   {"skip", part_skip},       {"stop", part_stop},     {"line", part_line},
};

int main(int argc, char **argv) {
  if (argc > 3)
    mv_runs = atoi(argv[3]) < 1 ? 1 : atoi(argv[3]) > 400 ? 400 : atoi(argv[3]);
  return tu_main(argc, argv, "syncclock", PART, (int)(sizeof PART / sizeof PART[0]));
}
