/* mdj_sync.h — BEAT SYNC and MASTER between players: who is the tempo master, and at which tempo a synced deck runs.
 * The logic alone, with no sockets in it.
 *
 * It speaks Pro DJ Link's terms (mdj_prolink.h), so CDJs, DJM mixers and our own players agree on one tempo master.
 * Every device's STATUS (port 50002, ~5 a second and on each change) says whether it plays, has a track, is MASTER or
 * synced, its tempo, its handoff field Mh and its Sync_n. A player's BEAT packet (50001) arrives on each beat it plays:
 * its arrival is the beat. From those a synced deck derives:
 *   tempo  pitch = master tempo / the local BPM of its own grid at the playhead, from nearly a standstill to just under
 *          +100 %, whatever the fader's range. From there on the pitch stands at the bound and the screen says so, like
 *          a CDJ's flashing BPM; no beat is held then.
 *   phase  the master's beat as a clock of our own, one for each player (mdj_beatclk.h), against our own phase from the
 *          grid: the error, to the nearest half beat (beats, not bars — the CDJ's BEAT SYNC).
 * The error is taken out in one of three ways, as on a CDJ-2000NXS2 (DECISIONS Q309):
 *   the skip   the deck goes there at once. For what has happened here: SYNC was switched on, we have given MASTER up,
 *              or the deck has been out of our hands (a hand on the platter, a CUE preview, a loop beside the beat, a
 *              stand) and runs by itself again. line_up asks for it, and the app does it (app_sync_line_up; from a
 *              stand and out of SEARCH as PLAY does: app_sync_start), within 1.5 s;
 *   the slide  an even bend of the tempo, in after 2.0 s whatever the size. For what has happened there: the master's
 *              beat has jumped, or comes back after a while, or another player has become master;
 *   the hold   (mdj_bc_hold) at most 1.5 %, for all that this takes in within those 2 s.
 * It is not taken out at all once the DJ has put the beat where he wants it (bpm_sync), nor, for the time being, in a
 * loop that runs beside the beat (loop_apart).
 *
 * MASTER goes the protocol's way (the dysentery analysis, "Tempo Master Handoff", and the real CDJ/DJM capture that
 * tests/sync_test.c replays):
 *   - With no master anywhere a deck simply becomes master.
 *   - Otherwise the deck that wants it sends the master a takeover REQUEST (0x26). The master answers YIELD (0x27) and
 *     names the newcomer in Mh of its status. The newcomer, seeing its own number there, asserts master. The old
 *     master, seeing that, drops it, sets Mh back to ff and its Sync_n to one more than any other player's.
 *   - A master that STOPS (paused, track ended or unloaded) while another deck is synced and playing names that deck in
 *     Mh unasked (the "unsolicited handoff"), and it takes over.
 *   - SYNC CONTROL packets (0x2a: sync on 10, off 20, become master 01, as a DJM's touch screen sends) act as the
 *     buttons.
 *   - A master that is silent for 8 s is gone (four missed keep-alives, as the device table counts), and a synced,
 *     playing deck takes master. Less would not do: a unit with A62 or older is silent for seconds while it loads a
 *     long track.
 *   - SYNC is a button state of its own, kept across MASTER as a CDJ keeps it: a synced player that takes master still
 *     shows SYNC, and follows the new master once it loses the role. So a deck that loses master follows the new one if
 *     its SYNC is on, and stays free at its tempo if not. (That can be a step in tempo for a deck on air. But a CDJ
 *     does it, and a mixed set of players must behave as one.)
 * Our own choices, where the protocol leaves them:
 *   - SYNC pressed with no master anywhere asks the peer it hears (playing first) to become master, with a sync
 *     control 01.
 *   - Two masters with no handoff between them (two MASTER presses at once, a master back after a silence, a network
 *     split and joined): the deck that is PLAYING keeps it; both playing or both not, the lower player number. A deck
 *     that loses master this way while it plays does not follow the other master, whose tempo may be anything: a deck
 *     on air would jump. Its SYNC goes off and it stays at its tempo (the fader takes over where it passes through it).
 *     Stopped, it follows as after a handoff.
 *   - MASTER needs a player number: before the claim is done (or with no free number) the button does nothing, for
 *     there would be two masters later.
 *   - The peer table never drops the master, the deck we follow or one a request is pending with to make room.
 *   - Taking master keeps the tempo the deck plays at: for a synced deck the master's tempo it matched, without the
 *     phase correction of that moment (a slide runs up to 25 % off). The tempo fader of a synced deck is parked and
 *     takes over again only once it passes through that pitch (the CDJ's tempo takeover), so nothing jumps.
 *   - "Plays", for the handovers and the two-masters rule, is what a player's play state says. A CDJ's PLAY flag (F
 *     bit 6) says more: it plays, and its beat can be followed. It goes off while a hand holds the platter, in a loop
 *     that is not whole beats, while CUE is held and on a track without beats. A scratch on the master is no reason to
 *     take MASTER from it, but there is no beat of it to hold on to.
 * FINDINGS Addendum 107
 *
 * Time is the caller's monotonic clock in true microseconds (the kernel's, corrected: mdj_tclk.h). A beat's time is the
 * kernel's receive time of its packet, nothing taken off (FINDINGS Addendum 100 §4). Everything integer. The main
 * loop's, never the audio thread's. */
#ifndef MDJ_SYNC_H
#define MDJ_SYNC_H
#include <stdint.h>
#include <string.h>
#include "mdj_beatclk.h"
#include "mdj_prolink.h"

/* as many as the device table (mdj_prolink.h MDJ_PL_DEVS): players 1..6, mixers, rekordbox and Beat Link instances */
#define MDJ_SYNC_PEERS           12
#define MDJ_SYNC_PEER_TIMEOUT_US 3000000 /* no status for 3 s: the peer is gone */
/* ... but the master (and the deck we follow): 8 s, four missed keep-alives */
#define MDJ_SYNC_MASTER_GONE_US  8000000
/* a number belongs to the address whose status comes under it, for as long as that one is heard. A second device that
 * says it has the same one (its number is fixed; two halves of a network were just joined) is passed over: its status
 * would read as the first one's, "I am not MASTER" as well. After this long a silence the number is the second one's.
 * A second is enough. In 18 public captures no two statuses of a CDJ were further apart than 0.52 s (17,326 of them),
 * nor of a DJM than 0.21 s, and each device spoke from one address. (Keep-alives, one in 2.00 s, are too seldom for
 * this.) FINDINGS Addendum 108 §15 */
#define MDJ_SYNC_NUMBER_US       1000000
#define MDJ_SYNC_NEVER           (INT64_MIN / 2)
#define MDJ_SYNC_STATUS_US       200000 /* our status: five a second while nothing changes (a CDJ's rate) */
/* a takeover request (or a handoff we offered) not completed in 2 s is dropped */
#define MDJ_SYNC_REQ_TIMEOUT_US  2000000
#define MDJ_SYNC_SILENT_BEATS    4       /* no beat packet for this many beats: nothing to correct by */
#define MDJ_SYNC_LOCKED_Q16      1310    /* 0.02 beat: the phase counts as in */
#define MDJ_SYNC_SLIDE_US        2000000 /* the slide's length, a CDJ's */
/* what the hold takes in within that time (1.5 % of it): anything beyond slides, */
#define MDJ_SYNC_HOLD_US         30000
/* ... once it has been so for this long. While the audio thread catches up after a stall, looks show an error that is
 * not in the sound (tests/stall_check.py) */
#define MDJ_SYNC_SURE_US         50000
/* a skip answers what has just happened at our deck. One that has been due for this long comes no more: the deck has
 * played on, and when the master gives its beat at last, that has happened there (the slide) */
#define MDJ_SYNC_LATE_US         1500000
/* So near to the beat a deck is left to the hold: no skip for it. A start is no other: up to 3 ms after the beat the
 * deck begins where it stands, that much late. Further on, the first hit of the kick would be cut, and the next beat is
 * half a second away. The hold has half of it in after 0.5 s, and all but 0.5 ms after 2 s (two units on the model, at
 * the DAC). It is less than a CDJ's own spread, whose PLAY came -8.7 to +4.1 ms from the beat (FINDINGS Addendum 107
 * §2, Addendum 108 §16) */
#define MDJ_SYNC_NEAR_US         3000
/* the deck follows between these: +100 %, the fader's own widest range (DECISIONS Q309), and nearly a stand. At one of
 * them, or past it, the deck stands there and holds no beat */
#define MDJ_SYNC_FASTEST_Q16     131072
#define MDJ_SYNC_SLOWEST_Q16     1024

typedef struct {
  uint8_t num; /* the device number: players 1..6, 0x21 a DJM, 0x11+ rekordbox */
  /* bpm100: the effective tempo x100 (the track's BPM at the playhead x pitch); 0 = none */
  uint32_t ip, bpm100, track_id, sync_n;
  mdj_beatclk_t clk; /* its beat, as a clock of ours */
  int64_t seen_us;   /* its last status */
  /* playing: by its play state; mh: its handoff field (0xff: none) */
  uint8_t playing, master, sync, has_track, is_mixer, mh;
  uint8_t beats; /* its beat can be followed (its PLAY flag) */
  /* the track's key (mdj_keyname.h index, -1 unknown) and its key shift: from a CDJ-3000's status or an MDJ's beacon */
  int8_t key, key_shift;
  char name[21];
  int64_t own_beat_us; /* its last beat that came from `ip` */
  /* a second device that says it has this number (MDJ_SYNC_NUMBER_US): its address, and its last status */
  uint32_t second_ip;
  int64_t second_us; /* (this one and own_beat_us: MDJ_SYNC_NEVER where there was none) */
} mdj_peer_t;

/* what the caller must send: a takeover request, a yield, a sync control */
enum { MDJ_SYNC_ACT_REQ = 1, MDJ_SYNC_ACT_YIELD, MDJ_SYNC_ACT_CTL };

typedef struct {
  uint8_t kind, to, cmd;
} mdj_sync_act_t;

typedef struct {
  uint8_t my_num;   /* our player number (0 until the claim is done: no status, no actions) */
  int sync, master; /* our SYNC and MASTER */
  uint8_t mh;       /* our handoff field: 0xff, or the player we are handing master to */
  uint32_t sync_n;  /* our Sync_n */
  /* our takeover request in flight: to whom, since when, answered */
  uint8_t req_to;
  int64_t req_us;
  int64_t mh_us; /* when we named mh */
  /* the peer we asked to become master (SYNC with no master), and when */
  uint8_t elect_num;
  int64_t elect_us;
  mdj_peer_t peer[MDJ_SYNC_PEERS];
  int npeer;
  uint8_t follow_num; /* the master we follow */
  int32_t pitch_q16;  /* the pitch the sync drives the deck with (while synced, and parked after) */
  /* the tempo match alone (the master's tempo / our grid's, in the range): what a synced deck keeps when it becomes
   * master. 0: none */
  int32_t target_q16;
  int32_t fader_q16; /* the fader's own pitch, as the app last computed it */
  int takeover;      /* SYNC released: the fader drives the deck again only once it has passed through pitch_q16 */
  /* the deck is to be put on the master's beat by a skip, once it runs by itself and that beat is known (the app does
   * it, and clears this: app_sync_line_up, app_sync_start) */
  int line_up;
  int64_t lined_us;  /* when that was done last, */
  int64_t agreed_us; /* ... and when the followed master's last packet came that agreed with the beat we have of it */
  int32_t slide_q16; /* the slide under way: its tempo offset, Q16 of the tempo, ... */
  int64_t slide_end_us; /* ... until then (a time gone by: none) */
  int64_t far_us;       /* since when our beat has been further off than the hold takes in (0: it is not) */
  /* our deck runs in a loop that far off the beat (halved without QUANTIZE; the master's beat has jumped): as on a CDJ
   * it is left alone till the loop is left, and skips then (app_sync_free; FINDINGS Addendum 107) */
  int loop_apart;
  /* the loaded track has no beat grid (rekordbox has not analysed it): the fader drives the deck, and SYNC waits for
   * the next track (DECISIONS Q309) */
  int no_beats;
  int out_of_range; /* the master's tempo is at a bound of what the deck can play, or past it: the deck stands there */
  int locked;       /* the phase is within 0.02 beat of the master */
  int32_t err_q16;  /* the last phase error, beats Q16, + = we are ahead (for the screen and the tests) */
  int err_known;    /* ... there was one: 0 while there is nothing to compare with (MDJ_SYNC_NOERR) */
  int driving;      /* the last look set the deck's tempo (mdj_sync_control): the screen shows the match then */
  /* the DJ has put the beat where he wants it (a nudge, a bend, a hot cue off the beat): the tempo is kept, the beat
   * let be, as on a CDJ. Until SYNC is pressed: PLAY, a new track or a new master change nothing of it (DECISIONS Q297,
   * Q311) */
  int bpm_sync;
  /* status pacing: due time, and "send one now" after a state change */
  int64_t tx_due_us;
  int changed;
  int handovers;     /* statistics: times this deck took master by a handover it did not ask for */
  int sync_wanted;   /* while master: the SYNC button (lit on a CDJ, followed once master is lost) */
  int me_playing;    /* our deck, as the last tick saw it (the two-masters rule) */
  int64_t master_us; /* when we last took master */
  int master_silent; /* ... and whether because the master we followed fell silent */
  /* master lost to another master while playing: SYNC went off instead of following (for the app's toast; it clears
   * it) */
  int sync_dropped;
  /* actions for the caller (mdj_sync_take_acts empties it) */
  mdj_sync_act_t act[8];
  int nact;
} mdj_sync_t;

static inline void mdj_sync_init(mdj_sync_t *s, uint8_t my_num) {
  memset(s, 0, sizeof *s);
  s->my_num = my_num;
  s->mh = 0xff;
  s->pitch_q16 = 65536;
  s->fader_q16 = 65536;
}

__attribute__((noinline, unused)) static void mdj_sync_act(mdj_sync_t *s, uint8_t kind, uint8_t to, uint8_t cmd) {
  if (s->nact < 8) {
    s->act[s->nact].kind = kind;
    s->act[s->nact].to = to;
    s->act[s->nact].cmd = cmd;
    s->nact++;
  }
}

static inline void mdj_sync_take_acts(mdj_sync_t *s) {
  s->nact = 0;
}

__attribute__((noinline, unused)) static mdj_peer_t *mdj_sync_peer(mdj_sync_t *s, uint8_t num) {
  for (int i = 0; i < s->npeer; i++)
    if (s->peer[i].num == num)
      return &s->peer[i];
  return 0;
}

/* the master among the peers: one that says so — while a handoff runs both do, and the one not handing it over (mh ff)
 * is it */
__attribute__((noinline, unused)) static mdj_peer_t *mdj_sync_master_peer(mdj_sync_t *s) {
  mdj_peer_t *m = 0;
  for (int i = 0; i < s->npeer; i++) {
    mdj_peer_t *p = &s->peer[i];
    if (!p->master)
      continue;
    if (!m || (m->mh != 0xff && p->mh == 0xff) || ((p->mh == 0xff) == (m->mh == 0xff) && p->num < m->num))
      m = p;
  }
  return m;
}

/* something a peer should hear of now (a transport press): our next status goes out at once */
static inline void mdj_sync_touch(mdj_sync_t *s) {
  s->changed = 1;
}

/* a synced deck is to be put on the beat (again): by the skip, as soon as that can be. No timing of the DJ's own stands
 * any more */
static inline void mdj_sync_line_up(mdj_sync_t *s) {
  s->line_up = 1;
  s->slide_end_us = 0;
  s->locked = 0;
  s->bpm_sync = 0;
  s->loop_apart = 0;
}

/* the DJ has put our deck's beat where it is by his own timing: as on a CDJ it keeps the master's tempo and lets the
 * beat be ("BPM SYNC", DECISIONS Q297) */
static inline void mdj_sync_own_timing(mdj_sync_t *s) {
  if (!s->sync || s->master || !s->driving || s->bpm_sync)
    return;
  s->bpm_sync = 1;
  s->line_up = 0;
  s->slide_end_us = 0;
  s->changed = 1;
}

/* our deck does not run by itself: it stands, a hand holds it, it runs in an uneven loop ... Nothing can be held to a
 * beat now; when it comes back it is put on the beat, unless the DJ has the beat where he wants it */
static inline void mdj_sync_away(mdj_sync_t *s) {
  s->slide_end_us = 0;
  if (!s->bpm_sync)
    s->line_up = 1;
}

/* our deck has been put on the master's beat, at now_us */
static inline void mdj_sync_lined_up(mdj_sync_t *s, int64_t now_us) {
  s->line_up = 0;
  s->lined_us = now_us;
}

/* taking master keeps the tempo the deck plays at. From a synced state (a handover, or MASTER pressed while synced) the
 * pitch the sync had set stays, and the fader takes over only once it passes through it: no lurch to the fader's
 * position. A takeover that is armed already (SYNC went off before) stays armed for the same reason */
__attribute__((noinline, unused)) static void mdj_sync_take_master(mdj_sync_t *s) {
  /* the matched tempo, without the phase correction of the moment */
  int keep = (s->sync && !s->master) || s->takeover;
  if (s->sync && !s->master && s->target_q16)
    s->pitch_q16 = s->target_q16;
  if (!s->master)
    s->sync_wanted = s->sync;
  s->master = 1;
  s->sync = 0;
  s->mh = 0xff;
  s->req_to = 0;
  s->elect_num = 0;
  s->line_up = 0;
  s->slide_end_us = 0;
  s->locked = 0;
  s->out_of_range = 0;
  s->follow_num = 0;
  s->bpm_sync = 0;
  s->changed = 1;
  s->takeover = keep && (s->fader_q16 > s->pitch_q16 ? s->fader_q16 - s->pitch_q16 : s->pitch_q16 - s->fader_q16) > 66;
}

/* we stop being master: Sync_n = one more than any other player's. With SYNC on we follow the new master, lined up with
 * it by the skip, as when SYNC is pressed (measured on a CDJ: FINDINGS Addendum 107). With SYNC off we stay free at our
 * tempo. follow=0 (master lost to another master while we play): SYNC goes off instead, the deck stays at its tempo and
 * an armed fader takeover stays armed */
static inline void mdj_sync_drop_master_(mdj_sync_t *s, int follow) {
  uint32_t mx = s->sync_n;
  for (int i = 0; i < s->npeer; i++)
    if (s->peer[i].sync_n > mx)
      mx = s->peer[i].sync_n;
  s->master = 0;
  s->mh = 0xff;
  s->sync_n = mx + 1;
  s->changed = 1;
  if (s->sync_wanted && follow) {
    s->sync = 1;
    s->takeover = 0;
    s->follow_num = 0;
    mdj_sync_line_up(s);
  } else if (s->sync_wanted) {
    s->sync = 0;
    s->sync_dropped = 1;
    s->takeover = (s->fader_q16 > s->pitch_q16 ? s->fader_q16 - s->pitch_q16 : s->pitch_q16 - s->fader_q16) > 66;
  }
  s->sync_wanted = 0;
}

static inline void mdj_sync_drop_master(mdj_sync_t *s) {
  mdj_sync_drop_master_(s, 1);
}

static inline mdj_peer_t *mdj_sync_pick(mdj_sync_t *s) {
  mdj_peer_t *best = 0;
  for (int i = 0; i < s->npeer; i++) {
    mdj_peer_t *p = &s->peer[i];
    if (!p->has_track || p->is_mixer)
      continue;
    if (!best || (p->playing && !best->playing))
      best = p;
  }
  return best;
}

/* a peer the table must keep when it is full: the master, the deck we follow, one we asked or named or asked to be
 * master. (A master that is dropped is taken for one that has gone: its follower would take master, again and again) */
static inline int mdj_sync_peer_kept(const mdj_sync_t *s, const mdj_peer_t *q) {
  return q->master || (s->follow_num && q->num == s->follow_num) || (s->req_to && q->num == s->req_to) ||
         (s->mh != 0xff && q->num == s->mh) || (s->elect_num && q->num == s->elect_num);
}

/* how long a silent peer stays: the master and the deck we follow 8 s, the others 3 s */
static inline int64_t mdj_sync_peer_life(const mdj_sync_t *s, const mdj_peer_t *q) {
  return q->master || (s->follow_num && q->num == s->follow_num) ? MDJ_SYNC_MASTER_GONE_US : MDJ_SYNC_PEER_TIMEOUT_US;
}

/* the entry becomes another device's: nothing of the beat or the key of the one before stays */
static inline void mdj_sync_peer_anew(mdj_peer_t *p, uint8_t num) {
  memset(p, 0, sizeof *p);
  p->num = num;
  p->key = -1;
  p->own_beat_us = p->second_us = MDJ_SYNC_NEVER;
  mdj_bc_init(&p->clk);
}

/* Does this address belong to a second device of that number? What comes from there is passed over, as its status is.
 * Its status says so, and not the address alone: a unit can have two addresses, and what it sends to all can come from
 * the other one (FINDINGS Addendum 60) */
static inline int mdj_sync_second(const mdj_peer_t *p, uint32_t ip, int64_t now_us) {
  return ip != p->ip && ip == p->second_ip && now_us - p->second_us < MDJ_SYNC_NUMBER_US;
}

/* ... or this beat? Its beats go to all, and are there up to two seconds before its first status, which goes to each
 * device that it knows. So while beats come from the player's own address (own_beat_us), no other one's are taken */
static inline int mdj_sync_beat_is_its(const mdj_peer_t *p, uint32_t ip, int64_t now_us) {
  return ip == p->ip || now_us - p->own_beat_us >= 2 * MDJ_SYNC_NUMBER_US;
}

/* a status arrived (a CDJ's or a mixer's, decoded by mdj_prolink.h; or the sim's PEER event) */
static inline void mdj_sync_status_rx(mdj_sync_t *s, const mdj_pl_status_t *st, uint32_t ip, const char *name,
                                      int64_t now_us) {
  if (!st->dev || st->dev == s->my_num)
    return;
  mdj_peer_t *p = mdj_sync_peer(s, st->dev);
  if (!p) {
    /* full: the least recently heard that matters to nobody */
    if (s->npeer >= MDJ_SYNC_PEERS) {
      int old = -1;
      for (int i = 0; i < s->npeer; i++) {
        const mdj_peer_t *q = &s->peer[i];
        if (mdj_sync_peer_kept(s, q))
          continue;
        if (old < 0 || q->seen_us < s->peer[old].seen_us)
          old = i;
      }
      if (old < 0)
        return;
      p = &s->peer[old];
    } else
      p = &s->peer[s->npeer++];
    mdj_sync_peer_anew(p, st->dev);
  } else if (p->ip != ip) {
    /* (but where we know of no MASTER, a second device that is one has the number at once: the first one, which is
     * none, would hide it for as long as it is there) */
    const int leads = mdj_pl_master(st) && !s->master && !mdj_sync_master_peer(s);
    if (now_us - p->seen_us < MDJ_SYNC_NUMBER_US && !leads) {
      p->second_ip = ip;
      p->second_us = now_us;
      return;
    }
    mdj_sync_peer_anew(p, st->dev);
  }
  const int was_synced = p->sync;
  p->ip = ip;
  p->seen_us = now_us;
  p->is_mixer = st->is_mixer;
  p->sync_n = st->sync_n;
  p->mh = st->mh;
  p->playing = mdj_pl_plays(st);
  p->beats = (uint8_t)mdj_pl_beats(st);
  p->master = mdj_pl_master(st) || (!st->is_mixer && st->mm);
  p->sync = mdj_pl_synced(st);
  p->has_track = st->is_mixer ? (st->bpm100 && st->bpm100 != 0xffff) : (st->play_state != 0 && st->track_type != 0);
  p->bpm100 = st->is_mixer ? (st->bpm100 == 0xffff ? 0 : st->bpm100) : mdj_pl_status_eff_bpm100(st);
  if (!p->has_track)
    p->bpm100 = 0;
  if (!p->beats || !p->has_track)
    mdj_bc_stop(&p->clk);
  else if (p->bpm100)
    mdj_bc_tempo(&p->clk, p->bpm100, now_us);
  p->track_id = st->rekordbox_id ^ ((uint32_t)st->track_dev << 24) ^ ((uint32_t)st->track_slot << 16);
  if (st->has_key) {
    p->key = st->key;
    p->key_shift = st->key_shift;
  }
  /* (a string of any length: the packet field is 20 bytes, the sim passes shorter ones) */
  if (name)
    snprintf(p->name, sizeof p->name, "%s", name);
  if (!s->my_num)
    return;
  /* the handoff: the master names us -> we assert master (asked for, or unsolicited) */
  if (p->master && p->mh == s->my_num && !s->master) {
    int asked = s->req_to == p->num;
    mdj_sync_take_master(s);
    s->master_us = now_us;
    s->master_silent = 0;
    if (!asked)
      s->handovers++;
    return;
  }
  /* we handed master to this player and it has asserted it: we drop it */
  if (s->master && s->mh == p->num && p->master && p->mh != s->my_num) {
    mdj_sync_drop_master(s);
    return;
  }
  /* two masters and no handoff between us (two presses at once, a master back after a silence): the playing deck keeps
   * it, then the lower number. We follow the other (SYNC on) unless we play as an established master: one that took
   * over from a silent master, or has been master for 2 s. The other one is then a master back from a silence, whose
   * tempo may be anything. A tie inside 2 s of an election (two SYNCs asking each other, two presses at once) follows:
   * the SYNC the DJ pressed, as on a CDJ. So does one between two decks that have just taken over from the same silent
   * master, both at once: the other was in SYNC until now, and plays the same beat */
  if (s->master && p->master && s->mh == 0xff && p->mh != s->my_num) {
    const int keep = s->me_playing != p->playing ? s->me_playing : s->my_num < p->num;
    const int just_now = now_us - s->master_us < MDJ_SYNC_REQ_TIMEOUT_US;
    if (!keep)
      mdj_sync_drop_master_(s, !s->me_playing || (just_now && (!s->master_silent || was_synced)));
  }
}

/* the beat of the master we follow has jumped: a second packet says so. Our deck slides after it. But if no packet has
 * agreed with the beat before it since we put the deck on that one, it was gone by then (SYNC pressed just after the
 * jump): the skip once more. Two packets come within two beats; after three the deck has played on for long, the
 * network silent, and it slides */
static inline void mdj_sync_jumped(mdj_sync_t *s, const mdj_beatclk_t *clk, int64_t now_us) {
  s->slide_end_us = 0;
  const int gone_by_then = s->agreed_us < s->lined_us;
  const int just_now = now_us - s->lined_us <= 3 * clk->len_us;
  if (!s->bpm_sync && gone_by_then && just_now)
    s->line_up = 1;
}

/* a beat packet from player num: its beat is now (t_us, our clock), at bpm100 effective. What its clock made of it
 * (MDJ_BC_*) */
__attribute__((noinline, unused)) static int mdj_sync_beat_rx(mdj_sync_t *s, uint8_t num, uint32_t bpm100,
                                                              int64_t t_us) {
  mdj_peer_t *p = mdj_sync_peer(s, num);
  /* (a beat before its first status: the status comes within 200 ms) */
  if (!p)
    return MDJ_BC_NONE;
  if (bpm100)
    p->bpm100 = bpm100;
  int did = mdj_bc_beat(&p->clk, t_us, p->bpm100);
  if (num != s->follow_num)
    return did;
  if (did == MDJ_BC_JUMPED)
    mdj_sync_jumped(s, &p->clk, t_us);
  if (did != MDJ_BC_NONE && !p->clk.jump)
    s->agreed_us = t_us;
  return did;
}

/* MDJ extras (our beacon): the key and key shift of a player of ours */
static inline void mdj_sync_extra_rx(mdj_sync_t *s, uint8_t num, int8_t key, int8_t key_shift) {
  mdj_peer_t *p = mdj_sync_peer(s, num);
  if (p) {
    p->key = key;
    p->key_shift = key_shift;
  }
}

/* a takeover request from player num: if we are master we yield (0x27 back, Mh = num in our status) */
static inline void mdj_sync_req_rx(mdj_sync_t *s, uint8_t num, int64_t now_us) {
  if (!s->my_num || !s->master || !num || num == s->my_num)
    return;
  mdj_sync_act(s, MDJ_SYNC_ACT_YIELD, num, 1);
  s->mh = num;
  s->mh_us = now_us;
  s->changed = 1;
}

/* the master's answer to our request */
static inline void mdj_sync_resp_rx(mdj_sync_t *s, uint8_t num, int yield) {
  if (yield || !s->req_to || num != s->req_to)
    return;
  s->req_to = 0;
  s->changed = 1;
}

/* MASTER button (or a sync control 01): take it — straight away when nobody is master, else ask the master; pressed
 * while master: release */
__attribute__((noinline, unused)) static void mdj_sync_master_press(mdj_sync_t *s, int64_t now_us) {
  /* released by its own button (not while handing it over); its SYNC as it was */
  if (s->master) {
    if (s->mh == 0xff) {
      s->master = 0;
      s->sync = s->sync_wanted;
      s->sync_wanted = 0;
      if (s->sync) {
        s->follow_num = 0;
        mdj_sync_line_up(s);
      }
      s->changed = 1;
    }
    return;
  }
  /* asked already (the answer is on its way); no player number yet: no MASTER */
  if (s->req_to || !s->my_num)
    return;
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (!m) {
    mdj_sync_take_master(s);
    s->master_us = now_us;
    s->master_silent = 0;
    return;
  }
  s->req_to = m->num;
  s->req_us = now_us;
  mdj_sync_act(s, MDJ_SYNC_ACT_REQ, m->num, 0);
}

/* SYNC button (or a sync control 10/20): on = follow the master (asking a peer to become one if there is none), off =
 * tempo takeover */
static inline void mdj_sync_press(mdj_sync_t *s, int64_t now_us) {
  /* the master follows nobody: the button's state is kept for later */
  if (s->master) {
    s->sync_wanted = !s->sync_wanted;
    s->changed = 1;
    return;
  }
  if (s->sync) { /* off, and the beat stays where it is, nudged or not (DECISIONS Q311) */
    s->sync = 0;
    s->line_up = 0;
    s->slide_end_us = 0;
    s->bpm_sync = 0;
    s->locked = 0;
    s->out_of_range = 0;
    s->follow_num = 0;
    /* parked until the fader passes through (within 0.1 %: already there) */
    s->takeover = (s->fader_q16 > s->pitch_q16 ? s->fader_q16 - s->pitch_q16 : s->pitch_q16 - s->fader_q16) > 66;
    s->changed = 1;
    return;
  }
  s->sync = 1;
  s->changed = 1;
  s->follow_num = 0;
  /* (without beats it is the fader's deck still, and where it was parked it stays) */
  if (!s->no_beats)
    s->takeover = 0;
  mdj_sync_line_up(s);
  if (!mdj_sync_master_peer(s) && s->my_num) {
    mdj_peer_t *best = mdj_sync_pick(s);
    if (best) {
      s->elect_num = best->num;
      s->elect_us = now_us;
      mdj_sync_act(s, MDJ_SYNC_ACT_CTL, best->num, MDJ_PL_SYNC_MASTER);
    }
  }
}

/* a sync control packet: what a DJM's touch screen (or another player's SYNC with no master) asks of us */
static inline void mdj_sync_ctl_rx(mdj_sync_t *s, uint8_t cmd, int64_t now_us) {
  int on = s->master ? s->sync_wanted : s->sync;
  if (cmd == MDJ_PL_SYNC_ON) {
    if (!on)
      mdj_sync_press(s, now_us);
    else if (s->bpm_sync) {
      /* (it is on, but the beat is the DJ's own: the order is to be in sync, so it is lined up again) */
      mdj_sync_line_up(s);
      s->changed = 1;
    }
  } else if (cmd == MDJ_PL_SYNC_OFF) {
    if (on)
      mdj_sync_press(s, now_us);
  } else if (cmd == MDJ_PL_SYNC_MASTER && !s->master)
    mdj_sync_master_press(s, now_us);
}

/* the tempo fader moved (or the range changed): the pitch the deck should run with. range_q16 = the tempo range (0: not
 * known) */
__attribute__((noinline, unused)) static int32_t mdj_sync_fader(mdj_sync_t *s, int32_t fader_q16, int32_t range_q16) {
  int32_t prev = s->fader_q16;
  s->fader_q16 = fader_q16;
  /* parked: the sync drives the pitch — only while there IS a master, and beats */
  if (s->sync && !s->master && !s->no_beats && mdj_sync_master_peer(s))
    return s->pitch_q16;
  if (s->takeover) {
    int through =
        (prev <= s->pitch_q16 && fader_q16 >= s->pitch_q16) || (prev >= s->pitch_q16 && fader_q16 <= s->pitch_q16);
    /* parked beyond a range narrowed since: the fader's end of travel takes over */
    int at_end = range_q16 > 0 && ((fader_q16 >= 65536 + range_q16 && s->pitch_q16 > 65536 + range_q16) ||
                                   (fader_q16 <= 65536 - range_q16 && s->pitch_q16 < 65536 - range_q16));
    if (through || at_end)
      s->takeover = 0;
    else
      return s->pitch_q16;
  }
  s->pitch_q16 = fader_q16;
  return fader_q16;
}

/* housekeeping once per input poll: peers that fell silent, requests that went unanswered, the master handoffs. Returns
 * 1 when our role changed here (the status and request handlers change it too). playing/has_track: our deck's */
static inline int mdj_sync_tick(mdj_sync_t *s, int playing, int has_track, int64_t now_us) {
  int changed = 0;
  s->me_playing = playing;
  for (int i = 0; i < s->npeer;) {
    if (now_us - s->peer[i].seen_us > mdj_sync_peer_life(s, &s->peer[i])) {
      s->peer[i] = s->peer[--s->npeer];
      changed = 1;
    } else
      i++;
  }
  /* no handoff came of it */
  if (s->req_to && (now_us - s->req_us > MDJ_SYNC_REQ_TIMEOUT_US || !mdj_sync_peer(s, s->req_to))) {
    s->req_to = 0;
    s->changed = 1;
  }
  /* the deck we asked has gone, or did not: ask again below */
  if (s->elect_num && (!mdj_sync_peer(s, s->elect_num) || now_us - s->elect_us > MDJ_SYNC_REQ_TIMEOUT_US))
    s->elect_num = 0;
  if (s->master) {
    /* named a successor that never took it */
    if (s->mh != 0xff && (now_us - s->mh_us > MDJ_SYNC_REQ_TIMEOUT_US || !mdj_sync_peer(s, s->mh))) {
      s->mh = 0xff;
      s->changed = 1;
    }
    /* stopped: unsolicited handoff to a synced, playing deck */
    if (s->mh == 0xff && (!playing || !has_track)) {
      for (int i = 0; i < s->npeer; i++) {
        mdj_peer_t *p = &s->peer[i];
        if (p->sync && p->playing && !p->master && !p->is_mixer) {
          s->mh = p->num;
          s->mh_us = now_us;
          s->changed = 1;
          break;
        }
      }
    }
  } else if (s->sync) {
    mdj_peer_t *m = mdj_sync_master_peer(s);
    /* a (new) master: our beat goes over to its one by the slide, or is put there where SYNC was pressed, or MASTER
     * given up (line_up) */
    if (m) {
      if (m->num != s->follow_num) {
        s->follow_num = m->num;
        s->slide_end_us = 0;
      }
      s->elect_num = 0;
    } else if (s->follow_num && playing && has_track && s->my_num) {
      /* the master we followed fell silent (or let go): a synced, playing deck takes it */
      mdj_sync_take_master(s);
      s->master_us = now_us;
      s->master_silent = 1;
      s->handovers++;
      changed = 1;
    } else if (!s->elect_num && s->my_num) {
      /* nobody to follow yet: ask the peer */
      s->follow_num = 0;
      mdj_peer_t *best = mdj_sync_pick(s);
      if (best) {
        s->elect_num = best->num;
        s->elect_us = now_us;
        mdj_sync_act(s, MDJ_SYNC_ACT_CTL, best->num, MDJ_PL_SYNC_MASTER);
      }
    }
  }
  if (changed)
    s->changed = 1;
  return changed;
}

/* our phase against the master's now, by our clock of its beat: beats Q16, to the nearest half beat, + when we are
 * ahead. MDJ_SYNC_NOERR when there is nothing to compare with: no master, one that stands, no beat of it yet, or none
 * for four beats. (The clock runs on then, and the deck beside it at the matched tempo; but correcting by it would be
 * answering a guess) */
#define MDJ_SYNC_NOERR MDJ_BC_NOPHASE

static inline int32_t mdj_sync_phase_err(mdj_sync_t *s, uint32_t my_phase_q16, int64_t now_us) {
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (!m || !m->beats)
    return MDJ_SYNC_NOERR;
  if (now_us - m->clk.packet_us > MDJ_SYNC_SILENT_BEATS * m->clk.len_us)
    return MDJ_SYNC_NOERR;
  return mdj_bc_err(&m->clk, my_phase_q16, now_us);
}

/* ... for PLAY and the skip, which move the deck there at once: also when the master has sent no beat for a while, for
 * the deck has to be somewhere */
static inline int32_t mdj_sync_play_err(mdj_sync_t *s, uint32_t my_phase_q16, int64_t now_us) {
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (!m || !m->beats)
    return MDJ_SYNC_NOERR;
  return mdj_bc_play_err(&m->clk, my_phase_q16, now_us);
}

/* THE SLIDE: a deck that is lined up finds itself further off the beat than the hold takes in within two seconds, and
 * by no doing of its own: the master's beat has jumped, or it is another master's, or the deck stalled. An even bend
 * from now on, over 2.0 s */
static inline int32_t mdj_sync_slide(mdj_sync_t *s, int64_t err_us, int64_t now_us) {
  s->slide_q16 = (int32_t)(-err_us * 65536 / MDJ_SYNC_SLIDE_US);
  s->slide_end_us = now_us + MDJ_SYNC_SLIDE_US;
  return s->slide_q16;
}

/* one look at the phase: is it in, and the correction it asks for, Q16 of the tempo. loops: our deck runs in a loop */
static inline int32_t mdj_sync_correct(mdj_sync_t *s, const mdj_peer_t *m, int32_t err, int loops, int64_t now_us) {
  const int slides = now_us < s->slide_end_us;
  s->err_known = err != MDJ_SYNC_NOERR;
  const int64_t far_us = s->far_us;
  s->far_us = 0;
  if (!s->err_known) {
    s->err_q16 = 0;
    s->locked = 0;
    return slides ? s->slide_q16 : 0;
  }
  s->err_q16 = err;
  s->locked = err <= MDJ_SYNC_LOCKED_Q16 && err >= -MDJ_SYNC_LOCKED_Q16;
  /* (the DJ's own timing; or the skip is still to come) */
  if (s->bpm_sync || s->line_up)
    return 0;
  if (slides)
    return s->slide_q16;
  const int64_t err_us = (int64_t)err * m->clk.len_us / 65536;
  if (err_us <= MDJ_SYNC_HOLD_US && err_us >= -MDJ_SYNC_HOLD_US)
    return mdj_bc_hold(&m->clk, err);
  s->far_us = far_us ? far_us : now_us;
  const int sure = now_us - s->far_us >= MDJ_SYNC_SURE_US;
  /* (a clock of one packet: that one may be late. The next one tells) */
  if (!sure || m->clk.n < 2)
    return 0;
  if (loops) {
    s->loop_apart = 1;
    return 0;
  }
  return mdj_sync_slide(s, err_us, now_us);
}

/* what a look at our beat is worth (app_sync_judges): nothing, for the deck does not run by itself or is not heard yet;
 * the beat it is held by; or that of a loop */
enum { MDJ_SYNC_UNJUDGED = 0, MDJ_SYNC_JUDGED, MDJ_SYNC_IN_A_LOOP };

/* the controller: our grid at the playhead (local BPM x100, beat phase Q16) -> the pitch to run with. judged: one of
 * these; unjudged it gets the match, and a slide under way.
 * Returns 1 when the deck's pitch should be set to s->pitch_q16 (synced to a master with a tempo), else 0. */
static inline int mdj_sync_control(mdj_sync_t *s, uint32_t my_bpm100, uint32_t my_phase_q16, int judged,
                                   int64_t now_us) {
  s->driving = 0;
  if (!s->sync || s->master)
    return 0;
  mdj_peer_t *m = mdj_sync_master_peer(s);
  if (!m || !m->bpm100 || !my_bpm100)
    return 0;
  const int64_t match = ((int64_t)m->bpm100 << 16) / my_bpm100;
  const int64_t target = match > MDJ_SYNC_FASTEST_Q16   ? MDJ_SYNC_FASTEST_Q16
                         : match < MDJ_SYNC_SLOWEST_Q16 ? MDJ_SYNC_SLOWEST_Q16
                                                        : match;
  s->out_of_range = match >= MDJ_SYNC_FASTEST_Q16 || match <= MDJ_SYNC_SLOWEST_Q16;
  s->target_q16 = (int32_t)target;
  /* there the deck stands at the bound, and steady. Past it, its beat cannot be held at another tempo, and trying to
   * would make it swing (FINDINGS Addendum 100 §10). At the bound itself a deck that is behind could never catch up. A
   * CDJ stops at +100 % too (Addendum 107 §2) */
  if (s->out_of_range)
    s->slide_end_us = 0;
  const int comparable = judged && !s->out_of_range;
  const int32_t err = comparable ? mdj_sync_phase_err(s, my_phase_q16, now_us) : MDJ_SYNC_NOERR;
  const int32_t corr = mdj_sync_correct(s, m, err, judged == MDJ_SYNC_IN_A_LOOP, now_us);
  int64_t p = target + ((target * corr) >> 16);
  if (p > MDJ_SYNC_FASTEST_Q16)
    p = MDJ_SYNC_FASTEST_Q16;
  if (p < MDJ_SYNC_SLOWEST_Q16)
    p = MDJ_SYNC_SLOWEST_Q16;
  s->pitch_q16 = (int32_t)p;
  s->driving = 1;
  return 1;
}

/* What the screen shows while the sync drives the deck: the match, and the master's BPM as it states it. Not the
 * correction of the moment, which is the sync's own business and would move the figure all the time. 0: the deck's own.
 * At the bound of the tempo range that is the bound, so the BPM is the deck's */
static inline int32_t mdj_sync_shown_q16(const mdj_sync_t *s) {
  return s->driving ? s->target_q16 : 0;
}

static inline uint32_t mdj_sync_shown_bpm100(mdj_sync_t *s) {
  mdj_peer_t *m = mdj_sync_master_peer(s);
  return s->driving && !s->out_of_range && m ? m->bpm100 : 0;
}

/* a new track is on the deck (a CDJ keeps SYNC on across a load). One with beats is put on the beat as it starts,
 * unless BPM SYNC stands. One without plays at its own fader's tempo from now on, and the fader works at once; SYNC
 * waits for the next track */
static inline void mdj_sync_new_track(mdj_sync_t *s, int has_beats) {
  s->no_beats = !has_beats;
  if (!s->sync || s->master)
    return;
  s->changed = 1;
  s->locked = 0;
  s->takeover = 0;
  mdj_sync_away(s);
  if (has_beats)
    return;
  s->driving = 0;
  s->out_of_range = 0;
  s->target_q16 = 0;
  s->pitch_q16 = s->fader_q16;
}

/* status pacing: one every MDJ_SYNC_STATUS_US, or now after a change */
static inline int mdj_sync_tx_due(mdj_sync_t *s, int64_t now_us) {
  if (s->changed || now_us >= s->tx_due_us) {
    s->changed = 0;
    s->tx_due_us = now_us + MDJ_SYNC_STATUS_US;
    return 1;
  }
  return 0;
}

/* our flags for the status: master (F bit 5), SYNC (F bit 4: a master shows the SYNC it had, as a CDJ does), BPM SYNC
 * (F bit 1: in SYNC, but the beat is the DJ's own) */
static inline uint8_t mdj_sync_flags(const mdj_sync_t *s) {
  int synced = s->sync || (s->master && s->sync_wanted);
  int own = s->sync && !s->master && s->bpm_sync;
  return (uint8_t)((s->master ? MDJ_PL_F_MASTER : 0) | (synced ? MDJ_PL_F_SYNC : 0) | (own ? MDJ_PL_F_BPMSYNC : 0));
}
#endif
