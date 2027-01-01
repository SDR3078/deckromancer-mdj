/* stickmount_test — the stick fixes of release A59's second step (FINDINGS Addendum 82 §11-§12; DECISIONS Q49, Q54,
 * Q196): the ninth review's stick-1 and stick-2 and the eighth review's critic-2. The player (src/mdj_player.c, its
 * main renamed) is built into this test and run in its sim mode, as tests/stickwrite_test.c runs it, with three of its
 * system calls answered here (the player is not changed):
 *  - rename and access: while the test "flags" the stick, a rename onto the settings file or an ANLZ file fails EROFS,
 *    and from then on a write access to the stick's folder is refused EROFS, as the kernel answers it for a read-only
 *    mount: the unit's 2.6.31 FAT, finding its FAT inconsistent during a write, sets the mount read-only
 *    (errors=remount-ro, its default) and the write fails;
 *  - fsync: while armed, the first fsync after the settings file's rename fails EIO (the folder's: mdj_replace then
 *    cannot say the new file is on the stick, as a pull mid-write leaves it).
 * The renames the player tries are counted (onto the settings file, onto an ANLZ file), and its write accesses to the
 * stick's folder.
 *   stickmount_test --synthetic TESTDATA_DIR WORKDIR LOG   (no library: a stick folder made in WORKDIR, the synthetic
 *                                                          track)
 *  1. stick-2: a settings replace not known to be on the stick is a failed try ("... is not known to be on the stick"),
 *     the change still pending, tried again 10 s later, three tries and the WRITE ERROR toast; once the fsync works, a
 *     remount's try writes it and it is no longer pending. Before: counted saved at the first try, nothing logged, the
 *     change could revert unseen.
 *  2. stick-1, the settings: the kernel sets the stick read-only during a settings write: that try is the last (the log
 *     line saying so, the READ-ONLY toast), the change pending; no rename, no try for the next 120 s of the device main
 *     loop's flush, the shutdown's flush included, nor after the long-EJECT remount (app_stick_remount). Before: tried
 *     again 10 s and 20 s later after the read-write remount that clears the kernel's flag, writing to the FAT it had
 *     found damaged.
 *  3. stick-1, the cues: the kernel sets it read-only during a cue write (the synthetic track's ANLZ copies): cue
 *     write-back off at once ("until the stick is re-inserted"), the READ-ONLY toast; the next cue edit tries no write.
 *     Before: retried 5 s later. And the player asked the kernel (a write access to the stick's folder), as on the unit
 *     (13 checks).
 *   stickmount_test STICK WORKDIR LOG   (STICK holds PIONEER/rekordbox/export.pdb: the sticks are made in WORKDIR, the
 *                                       export linked)
 *  4. stick-1 through the mounts: the flag set during a write on a mounted stick ends its tries, and only a re-insert
 *     (pulled, put back, its folder writable again) writes the next change.
 *  5. critic-2, the MDJ-900 (0x0d): stick K1's MDJ_KEYMAP.txt (a key, PITCH=, JOG=, ROTATE=, BROWSE_DIR=, an LED line)
 *     in force; K2, no file: every key, PITCH=, JOG=, ROTATE=, the directions and the LED map back to the unit's
 *     measured defaults (the defaults and mdj_keymap_unit's MDJ-900 table: HARDWARE-ABI, 2026-11-16), PLAY and CUE
 *     among them; K3, JOG= alone: that, and the rest the defaults; K1 again: its file again. Before: K1's file stayed
 *     in force on K2 and K3.
 *  6. critic-2, a unit type whose defaults have no PLAY and CUE (0x11, the MDJ-500): K4's file maps PLAY, CUE and SYNC;
 *     K2, no file: PLAY and CUE keep their buttons (the reset the eighth review suggested left them unmapped), SYNC and
 *     the rest the defaults; K5, PLAY=- alone: PLAY unmapped, as its file says, CUE still kept.
 *   stickmount_test --diag WORKDIR LOG   (release A59's fourth step, FINDINGS Addendum 82 §23: the second check's low
 *                                        on app_diag)
 *  7. the first-boot diagnostics on a stick the player cannot make writable (MDJ_DIAG on a write-protected FAT: the
 *     unit's kernel refuses its read-write remount EACCES, MDJ_SIM_RWFAIL=13 here; the mount stays read-only, so a
 *     write access is refused EROFS and a mkdir on it EROFS, EEXIST for a folder already there, 2.6.31's lookup_create
 *     answering first): the dump stops at the failed remount, says so in the log and on the screen, makes nothing and
 *     keeps MDJ_DIAG; the stick is not taken for a FAT the kernel set read-only (no stick-1 line, its settings and cue
 *     writes still on), so a later settings change is tried three times and ends with the READ-ONLY toast, as on any
 *     write-protected stick (4 checks). Before: the remount's result was ignored, the dump went on to its first new
 *     folder, and the read-only remount after its refusal found the mount read-only: stick-1's line, writes off until a
 *     re-insert, and the settings left pending without a word.
 * Prints PASSED, or a FAIL line for each check that does not hold. (Built against an older player with -DSM_OLD: the
 * unit type's map then is not marked applied, a field that player does not have.) */
#define _GNU_SOURCE 1 /* src/mdj_player.c's own first definition: the headers below are read before it */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>
#include <fcntl.h>
#include <dirent.h>
#include <sys/stat.h>
static int sm_flag, sm_ro, sm_fsync_arm, sm_fsync_next, sm_ren_set, sm_ren_anlz, sm_acc_w, sm_mkdir_ro, sm_mkdirs;
static char sm_dir[700];

/* the stick's mount read-only (the kernel's flag) or not */
static void sm_table(int ro) {
  sm_ro = ro;
}

static int sm_access(const char *p, int m) {
  if ((m & W_OK) && !strcmp(p, sm_dir)) {
    sm_acc_w++;
    if (sm_ro) {
      errno = EROFS;
      return -1;
    }
  }
  return access(p, m);
}

static int sm_rename(const char *o, const char *n) {
  size_t l = strlen(n);
  int set = l >= 16 && !strcmp(n + l - 16, "mdj_settings.txt"),
      anlz = l >= 4 && (!strcmp(n + l - 4, ".DAT") || !strcmp(n + l - 4, ".EXT"));
  sm_ren_set += set;
  sm_ren_anlz += anlz;
  /* the kernel sets the FAT read-only, the write fails */
  if (sm_flag && (set || anlz)) {
    sm_table(1);
    errno = EROFS;
    return -1;
  }
  int r = rename(o, n);
  if (!r && set && sm_fsync_arm)
    sm_fsync_next = 1;
  return r;
}

static int sm_fsync(int fd) {
  if (sm_fsync_next) {
    sm_fsync_next = 0;
    errno = EIO;
    return -1;
  }
  return fsync(fd);
}

/* armed (case 7): a mkdir on the stick as a read-only mount answers it */
static int sm_mkdir(const char *p, mode_t m) {
  size_t l = strlen(sm_dir);
  struct stat st;
  if (sm_mkdir_ro && !strncmp(p, sm_dir, l) && p[l] == '/') {
    sm_mkdirs++;
    errno = stat(p, &st) == 0 ? EEXIST : EROFS;
    return -1;
  }
  return mkdir(p, m);
}

#define rename(o, n) sm_rename(o, n)
#define mkdir(p, m)  sm_mkdir(p, m)
#define fsync(fd)    sm_fsync(fd)
#define access(p, m) sm_access(p, m)
#define main         mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main
#undef mkdir
#undef rename
#undef fsync
#undef access
#include "check.h"

/* the words of a check here say what is wrong, so nothing is said of one that holds */
#undef CHECK
#define CHECK(condition, ...)                         \
  do {                                                \
    check_holds = !!(condition);                      \
    if (check_holds)                                  \
      oks++;                                          \
    else                                              \
      check_says(0, __FILE__, __LINE__, __VA_ARGS__); \
  } while (0)

static const char *g_log;

static long log_lines(const char *pat) {
  fflush(stderr);
  FILE *f = fopen(g_log, "r");
  if (!f)
    return -1;
  char l[1024];
  long n = 0;
  while (fgets(l, sizeof l, f))
    if (strstr(l, pat))
      n++;
  fclose(f);
  return n;
}

static app_t *new_app(const char *stick) { /* as the player's main sets up its sim (tests/stickwrite_test.c's) */
  app_t *a = calloc(1, sizeof *a);
  a->au.run = 1;
  pthread_mutex_init(&a->dk.mx, 0);
  a->dk.pitch_q16 = 65536;
  a->ui.t0_us = mdj_now_us();
  a->dk.ev_key = -1;
  a->ui.deck_snap = calloc(1, sizeof(mdj_deck_t));
  mdj_settings_defaults(&a->cfg.set);
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  mdj_keymap_default(&a->inp.km);
  mdj_input_idle(&a->inp.in);
  a->simu.sim = 1;
  a->net.bt.idx = INT64_MIN;
  a->dk.fader_q16 = 65536;
  app_apply_settings(a);
  return a;
}

static void free_app(app_t *a) {
  if (a->trk.have_track) {
    a->trk.cue_write = 0;
    app_unload(a);
  }
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a);
}

/* the device main loop's settings flush for `secs` seconds on the sim's clock: the flushes */
static int device_loop(app_t *a, int secs) {
  int n = 0;
  int64_t end = a->simu.sim_now_us + (int64_t)secs * 1000000;
  for (; a->simu.sim_now_us < end; a->simu.sim_now_us += 2000)
    if (a->cfg.set.dirty && a->simu.sim_now_us - a->cfg.set.dirty_since_us > 2000000) {
      n++;
      app_settings_flush(a);
    }
  return n;
}

static void change_setting(app_t *a) {
  a->cfg.set.zoom_i = (a->cfg.set.zoom_i + 1) % MDJ_ZOOM_N;
  mdj_settings_touch(&a->cfg.set, a->simu.sim_now_us);
}

static int exists(const char *p) {
  struct stat st;
  return lstat(p, &st) == 0;
}

static void put(const char *p, const char *s) {
  FILE *f = fopen(p, "w");
  if (f) {
    fputs(s, f);
    fclose(f);
  }
}

static int copy(const char *from, const char *to) {
  FILE *i = fopen(from, "rb"), *o = i ? fopen(to, "wb") : 0;
  char b[4096];
  size_t n;
  int ok = i && o;
  while (ok && (n = fread(b, 1, sizeof b, i)) > 0)
    ok = fwrite(b, 1, n, o) == n;
  if (i)
    fclose(i);
  if (o && fclose(o))
    ok = 0;
  return ok;
}

static void synthetic_part(const char *td, const char *work) {
  snprintf(sm_dir, sizeof sm_dir, "%s/sa", work);
  char p[800];
  mkdir(sm_dir, 0755);
  snprintf(p, sizeof p, "%s/MDJ", sm_dir);
  mkdir(p, 0755);
  /* (the player's folder chain fsyncs PIONEER/ too) */
  snprintf(p, sizeof p, "%s/PIONEER", sm_dir);
  mkdir(p, 0755);
  sm_table(0);
  app_t *a = new_app(sm_dir);
  a->simu.sim_now_us = mdj_now_us();
  a->usb.stick_present = 1;
  a->usb.stick_write = 1;
  snprintf(a->cfg.set.path, sizeof a->cfg.set.path, "%s/MDJ/mdj_settings.txt", sm_dir);
  /* a first file on the stick */
  a->cfg.set.dirty = 0;
  change_setting(a);
  device_loop(a, 10);
  CHECK(!a->cfg.set.dirty && exists(a->cfg.set.path), "the first settings file was not written (dirty %d)",
        a->cfg.set.dirty);

  /* 1. stick-2 */
  const char *NK = "is not known to be on the stick (";
  long k0 = log_lines(NK), t0 = log_lines("toast: USB WRITE ERROR: SETTINGS NOT SAVED");
  int r0 = sm_ren_set;
  sm_fsync_arm = 1;
  change_setting(a);
  int n = device_loop(a, 120);
  CHECK(n == 3 && sm_ren_set - r0 == 3 && log_lines(NK) - k0 == 3,
        "stick-2: %d flush(es), %d rename(s), %ld 'not known to be on the stick' line(s) in 120 s, want 3, 3 and 3", n,
        sm_ren_set - r0, log_lines(NK) - k0);
  CHECK(
      log_lines(
          "is not known to be on the stick (Input/output error): settings stay pending (try 1 of 3, the next in 10 s)") >=
              1 ||
          log_lines(
              "is not known to be on the stick (I/O error): settings stay pending (try 1 of 3, the next in 10 s)") >= 1,
      "stick-2: the first try is not logged as a failed try with its reason");
  CHECK(a->cfg.set.dirty && !strcmp(a->ui.toast, "USB WRITE ERROR: SETTINGS NOT SAVED") &&
            log_lines("toast: USB WRITE ERROR: SETTINGS NOT SAVED") - t0 == 1,
        "stick-2: the change was counted saved (dirty %d) or the screen not told once (toast '%s')", a->cfg.set.dirty,
        a->ui.toast);
  sm_fsync_arm = 0;
  snprintf(a->usb.stick_dev, sizeof a->usb.stick_dev, "/dev/sim");
  app_stick_remount(a);
  n = device_loop(a, 30);
  CHECK(n == 1 && !a->cfg.set.dirty,
        "stick-2: the fsync working again, a remount's try did not save it (%d flush(es), dirty %d)", n,
        a->cfg.set.dirty);

  /* 2. stick-1, the settings */
  const char *KRO = "read-only during a write (a damaged FAT?): nothing more is written to it until it is re-inserted";
  long q0 = log_lines(KRO), u0 = log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED");
  r0 = sm_ren_set;
  /* 120 s of the loop, the shutdown's flush */
  sm_flag = 1;
  change_setting(a);
  n = device_loop(a, 120);
  app_settings_flush(a);
  CHECK(
      n == 1 && sm_ren_set - r0 == 1,
      "stick-1: %d flush(es), %d rename(s) onto the settings file after the kernel set the stick read-only, want 1 and 1",
      n, sm_ren_set - r0);
  CHECK(
      log_lines(KRO) - q0 == 1 &&
          log_lines(
              "(Read-only file system): settings stay pending (try 1 of 3; not again until the stick is mounted again)") ==
              1,
      "stick-1: the kernel's read-only flag or the try that ended the tries is not logged once");
  CHECK(
      !strcmp(a->ui.toast, "USB READ-ONLY: SETTINGS NOT SAVED") &&
          log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED") - u0 == 1 && a->cfg.set.dirty && !a->usb.stick_write,
      "stick-1: the screen not told READ-ONLY once (toast '%s'), the change dropped (dirty %d) or the stick still written to (%d)",
      a->ui.toast, a->cfg.set.dirty, a->usb.stick_write);
  long p0 = log_lines("settings stay pending (try ");
  /* the long-EJECT remount: the same damaged FAT (the loop calls the flush, which returns at its guard: counted by its
   * tries) */
  sm_flag = 0;
  app_stick_remount(a);
  change_setting(a);
  device_loop(a, 60);
  CHECK(sm_ren_set - r0 == 1 && log_lines("settings stay pending (try ") == p0 && a->cfg.set.dirty,
        "stick-1: tried again after the long-EJECT remount (%d rename(s), %ld try line(s))", sm_ren_set - r0,
        log_lines("settings stay pending (try ") - p0);

  /* 3. stick-1, the cues */
  char dat[800], ext[800], mp3[800];
  snprintf(mp3, sizeof mp3, "%s/synth_caseD_lame.mp3", td);
  snprintf(p, sizeof p, "%s/synth_caseD.DAT", td);
  snprintf(dat, sizeof dat, "%s/cue.DAT", work);
  copy(p, dat);
  snprintf(p, sizeof p, "%s/synth_caseD.EXT", td);
  snprintf(ext, sizeof ext, "%s/cue.EXT", work);
  copy(p, ext);
  app_t *c = new_app(sm_dir);
  c->usb.stick_present = 1;
  c->usb.stick_write = 1;
  c->simu.sim_save_cues = 1;
  c->trk.cue_write = 1;
  int lr = app_load_files(c, mp3, dat, ext, 0);
  CHECK(lr == 0 && c->dk.deck && c->trk.anlz[0].path[0],
        "stick-1 (cues): the synthetic track did not load with its ANLZ copies (%d)", lr);
  if (!lr && c->dk.deck) {
    int a0 = sm_ren_anlz;
    long w0 = log_lines("cue write-back off until the stick is re-inserted"),
         ro0 = log_lines("toast: USB READ-ONLY: CUES NOT SAVED");
    sm_table(0);
    c->usb.stick_write = 1;
    sm_flag = 1;
    pthread_mutex_lock(&c->dk.mx);
    mdj_hot_press(c->dk.deck, 0, 0);
    mdj_hot_release(c->dk.deck, 0);
    pthread_mutex_unlock(&c->dk.mx);
    app_save_cues(c, mdj_now_us());
    int a1 = sm_ren_anlz;
    CHECK(
        a1 - a0 >= 1 && !c->trk.cue_write && log_lines("cue write-back off until the stick is re-inserted") - w0 == 1 &&
            log_lines("toast: USB READ-ONLY: CUES NOT SAVED") - ro0 == 1,
        "stick-1 (cues): the write the kernel's flag failed did not end the write-back at once (%d rename(s), cue_write %d, toast '%s')",
        a1 - a0, c->trk.cue_write, c->ui.toast);
    sm_flag = 0;
    pthread_mutex_lock(&c->dk.mx);
    mdj_hot_press(c->dk.deck, 1, 0);
    mdj_hot_release(c->dk.deck, 1);
    pthread_mutex_unlock(&c->dk.mx);
    app_save_cues(c, mdj_now_us() + 6000000);
    CHECK(sm_ren_anlz == a1,
          "stick-1 (cues): the next cue edit tried a write (%d rename(s)) on the stick the kernel had set read-only",
          sm_ren_anlz - a1);
  }
  CHECK(sm_acc_w > 0, "the player never asked whether the stick may be written (its write accesses: %d)", sm_acc_w);
  free_app(c);
  free_app(a);
}

/* a stick of its own in WORK: the export linked in, MDJ_KEYMAP.txt with `km` (none for 0) */
static void stick_make(char *out, size_t cap, const char *work, const char *name, const char *pdb, const char *km) {
  char p[900];
  snprintf(out, cap, "%s/%s", work, name);
  mkdir(out, 0755);
  snprintf(p, sizeof p, "%s/PIONEER", out);
  mkdir(p, 0755);
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox", out);
  mkdir(p, 0755);
  snprintf(p, sizeof p, "%s/PIONEER/rekordbox/export.pdb", out);
  if (!exists(p) && symlink(pdb, p))
    perror(p);
  snprintf(p, sizeof p, "%s/MDJ_KEYMAP.txt", out);
  remove(p);
  if (km)
    put(p, km);
}

static void swap_to(app_t *a, const char *stick) {
  app_stick_gone(a);
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", stick);
  a->simu.sim_usb_absent = 0;
  app_mount_stick(a);
}

/* the map against `ref`, every key and setting; the LED map against `led` */
static int same_map(const mdj_keymap_t *k, const mdj_keymap_t *ref, char *why, size_t cap) {
  for (int i = 0; i < K__N; i++)
    if (k->bank[i] != ref->bank[i] ||
        (ref->bank[i] >= 0 &&
         (k->centre[i] != ref->centre[i] || k->win[i] != ref->win[i] || k->layer[i] != ref->layer[i]))) {
      snprintf(why, cap, "%s at %d:%u/%u, the defaults %d:%u/%u", mdj_key_names[i], k->bank[i], k->centre[i], k->win[i],
               ref->bank[i], ref->centre[i], ref->win[i]);
      return 0;
    }
  if (k->pitch_min != ref->pitch_min || k->pitch_mid != ref->pitch_mid || k->pitch_max != ref->pitch_max) {
    snprintf(why, cap, "PITCH %d:%d:%d", k->pitch_min, k->pitch_mid, k->pitch_max);
    return 0;
  }
  if (k->jog_ticks != ref->jog_ticks || k->rotate != ref->rotate || k->browse_dir != ref->browse_dir ||
      k->jog_dir != ref->jog_dir) {
    snprintf(why, cap, "JOG %d ROTATE %d BROWSE_DIR %d JOG_DIR %d", k->jog_ticks, k->rotate, k->browse_dir, k->jog_dir);
    return 0;
  }
  return 1;
}

static int same_leds(const int8_t *led, char *why, size_t cap) {
  for (int i = 0; i < LED__N; i++)
    if (mdj_led_bit[i] != led[i]) {
      snprintf(why, cap, "%s bit %d, the defaults %d", mdj_led_names[i], mdj_led_bit[i], led[i]);
      return 0;
    }
  return 1;
}

static void unit_applied(app_t *a, int ut) {
  /* as main does after the first mount */
  a->inp.unit_type = ut;
  mdj_keymap_unit(&a->inp.km, ut);
  mdj_led_unit(ut);
#ifndef SM_OLD
  a->inp.km_unit = 1;
#endif
}

static void mount_part(const char *stickarg, const char *work) {
  char pdb[800];
  snprintf(pdb, sizeof pdb, "%s/PIONEER/rekordbox/export.pdb", stickarg);
  char real[PATH_MAX];
  if (!realpath(pdb, real)) {
    CHECK(0, "no export at %s", pdb);
    return;
  }
  char s1[800], k1[800], k2[800], k3[800], k4[800], k5[800], why[200];
  /* 4. stick-1 through the mounts */
  stick_make(s1, sizeof s1, work, "s1", real, 0);
  snprintf(sm_dir, sizeof sm_dir, "%s", s1);
  sm_table(0);
  app_t *a = new_app(s1);
  a->simu.sim_now_us = mdj_now_us();
  int nl = app_mount_stick(a);
  CHECK(nl > 0 && a->usb.stick_write, "the stick %s did not mount with its library (%d)", s1, nl);
  int r0 = sm_ren_set;
  sm_flag = 1;
  change_setting(a);
  int n = device_loop(a, 60);
  CHECK(n == 1 && sm_ren_set - r0 == 1 && a->cfg.set.dirty && !a->usb.stick_write,
        "stick-1 (mounted): %d flush(es), %d rename(s), dirty %d, writable %d after the kernel's flag", n,
        sm_ren_set - r0, a->cfg.set.dirty, a->usb.stick_write);
  /* pulled and put back: a fresh mount */
  sm_flag = 0;
  sm_table(0);
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  change_setting(a);
  n = device_loop(a, 30);
  CHECK(nl > 0 && a->usb.stick_write && n == 1 && !a->cfg.set.dirty && sm_ren_set - r0 == 2,
        "stick-1 (mounted): the re-inserted stick's change not written (mount %d, writable %d, %d flush(es), dirty %d)",
        nl, a->usb.stick_write, n, a->cfg.set.dirty);
  free_app(a);

  /* 5. critic-2 on the MDJ-900 */
  stick_make(k1, sizeof k1, work, "k1", real,
             "HOT1=B0:1700\nPLAY=B2:900:30\nPITCH=-300:5:300\nJOG=4000\nROTATE=0\nBROWSE_DIR=1\nLED_PLAY=3\n");
  stick_make(k2, sizeof k2, work, "k2", real, 0);
  stick_make(k3, sizeof k3, work, "k3", real, "JOG=5000\n");
  /* the unit's measured defaults */
  mdj_keymap_t ref;
  mdj_keymap_default(&ref);
  mdj_keymap_unit(&ref, 0x0d);
  a = new_app(k1);
  nl = app_mount_stick(a);
  unit_applied(a, 0x0d);
  CHECK(nl > 0 && a->inp.km.bank[K_HOT1] == 0 && a->inp.km.centre[K_HOT1] == 1700 && a->inp.km.bank[K_PLAY] == 2 &&
            a->inp.km.centre[K_PLAY] == 900 && a->inp.km.pitch_mid == 5 && a->inp.km.jog_ticks == 4000 &&
            a->inp.km.rotate == 0 && a->inp.km.browse_dir == 1 && mdj_led_bit[LED_PLAY] == 3,
        "critic-2: K1's file not in force on the MDJ-900 (mount %d, PLAY %d:%u, JOG %d)", nl, a->inp.km.bank[K_PLAY],
        a->inp.km.centre[K_PLAY], a->inp.km.jog_ticks);
  swap_to(a, k2);
  CHECK(same_map(&a->inp.km, &ref, why, sizeof why),
        "critic-2: K2 (no MDJ_KEYMAP.txt) is not read with the unit's defaults: %s", why);
  CHECK(same_leds(mdj_led_900, why, sizeof why), "critic-2: K2's LED map is not the unit's: %s", why);
  CHECK(a->inp.km.bank[K_PLAY] == 2 && a->inp.km.centre[K_PLAY] == 2 && a->inp.km.bank[K_CUE] == 0 &&
            a->inp.km.centre[K_CUE] == 8,
        "critic-2: PLAY or CUE not on their measured buttons (PLAY %d:%u, CUE %d:%u)", a->inp.km.bank[K_PLAY],
        a->inp.km.centre[K_PLAY], a->inp.km.bank[K_CUE], a->inp.km.centre[K_CUE]);
  swap_to(a, k3);
  mdj_keymap_t r3 = ref;
  r3.jog_ticks = 5000;
  CHECK(same_map(&a->inp.km, &r3, why, sizeof why) && same_leds(mdj_led_900, why, sizeof why),
        "critic-2: K3 (JOG= alone) is not JOG=5000 and the defaults: %s", why);
  swap_to(a, k1);
  CHECK(a->inp.km.centre[K_PLAY] == 900 && a->inp.km.jog_ticks == 4000 && mdj_led_bit[LED_PLAY] == 3,
        "critic-2: K1 again: its file not read again (PLAY %u, JOG %d, LED_PLAY %d)", a->inp.km.centre[K_PLAY],
        a->inp.km.jog_ticks, mdj_led_bit[LED_PLAY]);
  free_app(a);

  /* 6. critic-2 where the defaults have no PLAY and CUE: the MDJ-500 (0x11) */
  /* mdj_lights.h's placeholders */
  static const int8_t led_def[LED__N] = {0,  1,  2,  3,  4, 21, 6,  7,  8,  16, 17, 18, 19,
                                         -1, -1, -1, -1, 9, -1, -1, -1, -1, -1, -1, -1, -1};
  stick_make(k4, sizeof k4, work, "k4", real, "PLAY=B2:2\nCUE=B0:8\nSYNC=B0:278\nJOG=140\n");
  stick_make(k5, sizeof k5, work, "k5", real, "PLAY=-\n");
  mdj_keymap_t r5;
  mdj_keymap_default(&r5);
  mdj_keymap_unit(&r5, 0x11);
  CHECK(r5.bank[K_PLAY] < 0 && r5.bank[K_CUE] < 0,
        "critic-2: the MDJ-500's defaults map PLAY or CUE: this case tests nothing");
  a = new_app(k4);
  nl = app_mount_stick(a);
  unit_applied(a, 0x11);
  swap_to(a, k2);
  mdj_keymap_t rk = r5;
  rk.bank[K_PLAY] = 2;
  rk.centre[K_PLAY] = 2;
  rk.win[K_PLAY] = MDJ_LADDER_WIN;
  rk.bank[K_CUE] = 0;
  rk.centre[K_CUE] = 8;
  rk.win[K_CUE] = MDJ_LADDER_WIN;
  CHECK(nl > 0 && same_map(&a->inp.km, &rk, why, sizeof why),
        "critic-2 (0x11): K2 after K4 is not the defaults with PLAY and CUE kept: %s", why);
  CHECK(same_leds(led_def, why, sizeof why), "critic-2 (0x11): K2's LED map is not the defaults: %s", why);
  swap_to(a, k5);
  CHECK(a->inp.km.bank[K_PLAY] < 0 && a->inp.km.bank[K_CUE] == 0 && a->inp.km.centre[K_CUE] == 8,
        "critic-2 (0x11): K5's PLAY=- not honoured, or CUE not kept (PLAY %d, CUE %d:%u)", a->inp.km.bank[K_PLAY],
        a->inp.km.bank[K_CUE], a->inp.km.centre[K_CUE]);
  free_app(a);
}

/* 7. the diagnostics on a stick the player cannot make writable */
static void diag_part(const char *work) {
  char p[800], f[800], why[200];
  snprintf(sm_dir, sizeof sm_dir, "%s/sd", work);
  mkdir(sm_dir, 0755);
  /* a stick used before */
  snprintf(p, sizeof p, "%s/PIONEER", sm_dir);
  mkdir(p, 0755);
  snprintf(p, sizeof p, "%s/MDJ", sm_dir);
  mkdir(p, 0755);
  snprintf(f, sizeof f, "%s/MDJ_DIAG", sm_dir);
  put(f, "");
  app_t *a = new_app(sm_dir);
  a->simu.sim_now_us = mdj_now_us();
  a->usb.stick_present = 1;
  a->usb.stick_write = 1;
  a->trk.cue_write = 1;
  snprintf(a->cfg.set.path, sizeof a->cfg.set.path, "%s/MDJ/mdj_settings.txt", sm_dir);
  mdj_fb_t fb;
  memset(&fb, 0, sizeof fb);
  fb.w = 480;
  fb.h = 272;
  fb.bpp = 16;
  fb.stride = 960;
  fb.pages = 1;
  fb.len = 480 * 272 * 2;
  /* the screen, as stickwrite_test's diag_boot has it */
  fb.mem = calloc(fb.len, 1);
  fb.fd = -1;
  a->ui.fb = fb;
  a->ui.have_fb = 1;
  /* write-protected: the mount stays read-only */
  snprintf(why, sizeof why, "%d", EACCES);
  setenv("MDJ_SIM_RWFAIL", why, 1);
  sm_table(1);
  sm_mkdir_ro = 1;
  const char *KRO = "read-only during a write (a damaged FAT?)",
             *REF = "diag: the stick cannot be made writable: nothing written, MDJ_DIAG kept";
  long k0 = log_lines(KRO), d0 = log_lines(REF), c0 = log_lines("diag: cannot create ");
  app_diag(a, -1);
  int drawn = 0;
  for (size_t i = 0; i < a->ui.fb.len && !drawn; i++)
    drawn = a->ui.fb.mem[i] != 0;
  CHECK(
      log_lines(REF) - d0 == 1 && drawn && log_lines("diag: cannot create ") == c0 && sm_mkdirs == 0,
      "diag: the stick that cannot be made writable: the refusal logged %ld time(s), drawn %d; the dump went on (%ld 'cannot create' line(s), %d mkdir(s) on the stick)",
      log_lines(REF) - d0, drawn, log_lines("diag: cannot create ") - c0, sm_mkdirs);
  CHECK(
      log_lines(KRO) == k0 && a->usb.stick_write && a->trk.cue_write,
      "diag: the stick it never made writable taken for a FAT the kernel set read-only (%ld line(s); writable %d, cue write-back %d)",
      log_lines(KRO) - k0, a->usb.stick_write, a->trk.cue_write);
  snprintf(p, sizeof p, "%s/MDJ/diag", sm_dir);
  CHECK(exists(f) && !exists(p),
        "diag: on the stick that cannot be written MDJ_DIAG was consumed (%d) or MDJ/diag made (%d)", !exists(f),
        exists(p));
  /* then a settings change (stickwrite_test's stick-3) */
  snprintf(why, sizeof why, "settings: the stick cannot be made writable (%s)", strerror(EACCES));
  long w0 = log_lines(why), t0 = log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED");
  change_setting(a);
  int n = device_loop(a, 120);
  CHECK(
      n == 3 && log_lines(why) - w0 == 3 && log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED") - t0 == 1 &&
          a->cfg.set.dirty,
      "diag: a later settings change on that stick: %d flush(es), %ld try line(s), %ld READ-ONLY toast(s), dirty %d (want 3, 3, 1 and 1)",
      n, log_lines(why) - w0, log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED") - t0, a->cfg.set.dirty);
  unsetenv("MDJ_SIM_RWFAIL");
  sm_mkdir_ro = 0;
  sm_table(0);
  free(a->ui.fb.mem);
  a->ui.have_fb = 0;
  free_app(a);
}

int main(int argc, char **argv) {
  int syn = argc == 5 && !strcmp(argv[1], "--synthetic"), dg = argc == 4 && !strcmp(argv[1], "--diag");
  if (!syn && argc != 4) {
    fprintf(
        stderr,
        "usage: stickmount_test --synthetic TESTDATA_DIR WORKDIR LOG | stickmount_test --diag WORKDIR LOG | stickmount_test STICK WORKDIR LOG\n");
    return 2;
  }
  const char *work = argv[syn ? 3 : 2];
  g_log = argv[syn ? 4 : 3];
  if (!freopen(g_log, "w", stderr)) {
    perror(g_log);
    return 2;
  }
  setvbuf(stderr, 0, _IONBF, 0);
  if (syn)
    synthetic_part(argv[2], work);
  else if (dg)
    diag_part(work);
  else
    mount_part(argv[1], work);
  if (fails)
    return verdict();
  printf("PASSED (%d checks)\n", oks); /* verify.sh asks for their number, too */
  return 0;
}
