/* stickwrite_test.c — the player's own stick write paths, driven as the device drives them (Addendum 58 seventh review
 * stick-2, stick-4, stick-1). The player (src/mdj_player.c, its main renamed) is built into this test and run in its
 * sim mode (the sim's remount; no device), so its sim-only MDJ_SIM_FSYNC_FAIL hook can make a folder fail to become
 * durable, as a write-protected, NTFS or full stick, or a pull, does.
 *   usage: stickwrite_test STICK WORKDIR LOG — STICK holds PIONEER/rekordbox/export.pdb and no MDJ/ (a copy: MDJ/ is
 *   made in it);
 *   WORKDIR is an empty folder (the diag's sticks, the stick with no library and the read-only one are made in it); the
 *   player's log goes to LOG and is read back.
 *  1. stick-2: a setting changed on a stick where MDJ/ cannot be made durable, then 120 s of the device main loop's
 *     settings flush (mdj_player.c's main loop, verbatim: a pass every 2 ms, a flush once the settings have been dirty
 *     for 2 s) on the sim's clock: three tries, 10 s apart, each logged, then none, the shutdown's flush included, and
 *     the settings still pending, the screen told; the stick pulled and put back (the player's own app_stick_gone and
 *     app_mount_stick): three more tries for a change; then, MDJ/ made durable, a re-insert and a change: one flush,
 *     the file written. The sixth round's player flushed on every pass from the first 2 s on (about 59,000 tries in 120
 *     s).
 *  2. stick-4: MDJ_DIAG on a stick without PIONEER/ (no rekordbox export: on the unit app_mount_stick still takes the
 *     first partition that mounts as the stick), two boots: nothing made, MDJ_DIAG kept, the reason logged and drawn on
 *     the screen. The sixth round's player made MDJ/, MDJ/diag/ and an empty MDJ/diag/<n> at each boot.
 *  3. stick-1: each level made durable before anything is made in it — with MDJ_SIM_FSYNC_FAIL=n the last n levels'
 *     fsyncs fail (3: MDJ/, 2: MDJ/diag/, 1: MDJ/diag/0), and the diag stops at that level with nothing made in it;
 *     without it the diag writes MDJ/diag/0, consumes MDJ_DIAG, and a second session writes MDJ/diag/1.
 * The eighth review's three (same file, same loop):
 *  4. stick-2: a write that fails once MDJ/ IS durable — the temp file's name a folder (EISDIR), and the sim-only
 *     MDJ_SIM_RWFAIL=30, a stick that cannot be made writable at all (EROFS): that round's model of the write-protected
 *     stick the finding was raised for, with an errno the unit's kernel does not give it (its read-write remount fails
 *     EACCES, and NTFS's succeeds: 11). Counted towards the same three tries, each logged, the screen told once a mount
 *     ("USB WRITE ERROR" / "USB READ-ONLY: SETTINGS NOT SAVED"), the change left pending. The seventh round's player
 *     dropped it with one log line: no toast, no back-off, every settings change for the rest of the session silently
 *     lost.
 *  5. stick-1: the long-EJECT remount (app_stick_remount) re-arms those three tries and keeps the pending change, which
 *     is what the give-up's own log line says. The seventh round's player re-armed on neither that nor a library-less
 *     re-insert, so after the third failure nothing was tried again for the rest of the power-on.
 *  6. stick-3: the diag's other two refusals (a level's mkdir fails, a level cannot be made durable) draw on the
 *     screen, as its no-PIONEER one does — MDJ_DIAG is the first boot with no serial console, so stderr alone says
 *     nothing to anyone.
 * And that round's own fix-up round (the same loop again):
 *  7. the reason each try names is the real one: a settings file that is not the player's own (a NUL byte, as UTF-16
 *     and RTF are) is refused by mdj_settings_save, which reports no errno, and the try now points at the reason logged
 *     above it instead of naming an errno that never happened ("Input/output error"). The file is left byte for byte.
 *  8. a mount that keeps vanishing (app_stick_remount once a second, as the main loop calls it): the pending change is
 *     still written, because a re-arm only ever brings the main loop's 2 s debounce nearer, never puts it off; and
 *     while the write keeps failing each such mount starts the three tries again, so the owner is told once per three,
 *     not once a mount.
 *  9. a re-insert whose library does not load does NOT re-arm the three tries (app_mount_stick returns before the
 *     settings reload) — and costs nothing, because such a mount never makes the stick writable, so nothing is written
 *     or logged. Pinned so FINDINGS §1.2 can state it; a mount that does load its library re-arms them.
 * 10. app_stick_remount's other arm: the device will not mount again, so the stick is treated as removed. In a sim the
 *     stick's own USB state answers the mount attempt now (as app_stick_probe's sim branch always did), which is what
 *     makes that arm reachable in a leg at all.
 * The ninth review's stick-3 (readonly_part: a stick of its own in WORKDIR, the export linked in and no MDJ/):
 * 11. the "USB READ-ONLY: SETTINGS NOT SAVED" toast's two real arms, each alone. 6 fails the read-write remount with
 *     EROFS, which makes both halves of the toast's `ro||e==EROFS` true at once, so a player that kept either half
 *     alone passed every check. On the unit's 2.6.31 kernel (read from its image): a write-protected stick's read-write
 *     remount fails EACCES (do_remount_sb: bdev_read_only), MDJ_SIM_RWFAIL=13 here, the `ro` half; an NTFS stick's
 *     succeeds and leaves it read-only (ntfs_remount ORs in MS_RDONLY), so on a stick without MDJ/ the mkdir of MDJ/
 *     fails EROFS, the `e==EROFS` half — here the sim's remount, which succeeds, and this test answering the player's
 *     mkdir as a read-only mount does (sw_mkdir below: the player is not changed). Each: three tries, each logged with
 *     its reason, the change left pending, nothing made on the stick, and the READ-ONLY toast once — where a player
 *     with either half alone toasts USB WRITE ERROR.
 * Prints PASSED, or a FAIL line for each check that does not hold. */
#define _GNU_SOURCE 1 /* src/mdj_player.c's own first definition: the two headers below are read before it */
#include <errno.h>
#include <sys/stat.h>
/* 11's NTFS stick: while sw_mount_ro is set, the player's mkdir (src/mdj_player.c and its headers, built in below) is
 * answered as on a read-only mount: EEXIST for a name that is there (2.6.31 sys_mkdirat's lookup_create answers first),
 * else EROFS (mnt_want_write). Otherwise it is mkdir itself. */
static int sw_mount_ro;

static int sw_mkdir(const char *p, mode_t m) {
  struct stat st;
  if (sw_mount_ro) {
    errno = lstat(p, &st) == 0 ? EEXIST : EROFS;
    return -1;
  }
  return mkdir(p, m);
}

#define mkdir sw_mkdir
#define main  mdj_player_main
#ifndef PLAYER_C
#define PLAYER_C "../src/mdj_player.c"
#endif
#include PLAYER_C
#undef main
#undef mkdir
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

static long log_lines(const char *pat) { /* lines of the player's log that contain pat */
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

static int exists(const char *d, const char *rel) {
  char p[700];
  struct stat st;
  snprintf(p, sizeof p, "%s/%s", d, rel);
  return lstat(p, &st) == 0;
}

static int empty_dir(const char *d, const char *rel) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  DIR *dd = opendir(p);
  if (!dd)
    return 0;
  struct dirent *e;
  int n = 0;
  while ((e = readdir(dd)))
    if (strcmp(e->d_name, ".") && strcmp(e->d_name, ".."))
      n++;
  closedir(dd);
  return n == 0;
}

static void touch_file(const char *d, const char *rel) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  FILE *f = fopen(p, "w");
  if (f)
    fclose(f);
}

static void write_file(const char *d, const char *rel, const void *b, size_t n) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  FILE *f = fopen(p, "wb");
  if (f) {
    fwrite(b, 1, n, f);
    fclose(f);
  }
}

static int file_is(const char *d, const char *rel, const void *b, size_t n) { /* the file, byte for byte (n < 64) */
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  FILE *f = fopen(p, "rb");
  if (!f)
    return 0;
  char got[64];
  size_t r = fread(got, 1, sizeof got, f);
  fclose(f);
  return r == n && !memcmp(got, b, n);
}

static void mk(const char *d, const char *rel) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  mkdir(p, 0755);
}

/* a file or an empty folder */
static void rm_rel(const char *d, const char *rel) {
  char p[700];
  snprintf(p, sizeof p, "%s/%s", d, rel);
  remove(p);
}

static app_t *new_app(const char *stick) { /* as the player's main sets up its sim */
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
  if (a->nav.have_lib)
    mdj_lib_free(&a->nav.lib);
  if (a->ui.have_fb)
    free(a->ui.fb.mem);
  free(a->nav.br.idx);
  free(a->ui.deck_snap);
  free(a);
}

/* the device main loop's settings flush for `secs` seconds on the sim's clock: the flushes made, the first `tmax` times
 * in t[] */
static int device_loop(app_t *a, int secs, int64_t *t, int tmax) {
  int n = 0;
  int64_t end = a->simu.sim_now_us + (int64_t)secs * 1000000;
  for (; a->simu.sim_now_us < end; a->simu.sim_now_us += 2000)
    if (a->cfg.set.dirty && a->simu.sim_now_us - a->cfg.set.dirty_since_us > 2000000) {
      if (n < tmax)
        t[n] = a->simu.sim_now_us;
      n++;
      app_settings_flush(a);
    }
  return n;
}

static void change_setting(app_t *a) {
  a->cfg.set.zoom_i = (a->cfg.set.zoom_i + 1) % MDJ_ZOOM_N;
  mdj_settings_touch(&a->cfg.set, a->simu.sim_now_us);
}

/* the same loop with a mount that keeps vanishing: app_stick_remount every `period_us`, as the main loop's
 * once-a-second block does for as long as path_is_mountpoint says our mount is gone (cdmp_supervisor's long-EJECT
 * umount, Addendum 42) */
static int device_loop_remount(app_t *a, int secs, int period_us) {
  int n = 0;
  int64_t end = a->simu.sim_now_us + (int64_t)secs * 1000000, next = a->simu.sim_now_us + period_us;
  for (; a->simu.sim_now_us < end; a->simu.sim_now_us += 2000) {
    if (a->simu.sim_now_us >= next) {
      next += period_us;
      app_stick_remount(a);
    }
    if (a->cfg.set.dirty && a->simu.sim_now_us - a->cfg.set.dirty_since_us > 2000000) {
      n++;
      app_settings_flush(a);
    }
  }
  return n;
}

static void settings_part(const char *stick, const char *work) {
  const char *MSG = "settings: MDJ/ could not be made durable on the stick";
  int64_t t[8];
  setenv("MDJ_SIM_FSYNC_FAIL", "1", 1);
  app_t *a = new_app(stick);
  a->simu.sim_now_us = mdj_now_us();
  int nl = app_mount_stick(a);
  CHECK(nl > 0 && a->usb.stick_present && a->usb.stick_write, "the stick %s did not mount with its library (%d)", stick,
        nl);
  a->cfg.set.dirty = 0;
  change_setting(a);
  long l0 = log_lines(MSG);
  int n = device_loop(a, 120, t, 8);
  CHECK(n == 3, "stick-2: %d settings flush(es) in 120 s of the device loop with MDJ/ not durable, want 3", n);
  for (int i = 1; i < n && i < 8; i++)
    CHECK(t[i] - t[i - 1] >= 9900000, "stick-2: tries %d and %d only %.3f s apart", i, i + 1, (t[i] - t[i - 1]) / 1e6);
  CHECK(log_lines(MSG) - l0 == 3, "stick-2: %ld log line(s) for the failed tries, want 3", log_lines(MSG) - l0);
  CHECK(log_lines("try 3 of 3; not again until the stick is mounted again") == 1,
        "stick-2: the give-up is not logged once");
  CHECK(!strcmp(a->ui.toast, "USB WRITE ERROR: SETTINGS NOT SAVED"), "stick-2: the screen was not told (toast '%s')",
        a->ui.toast);
  CHECK(a->cfg.set.dirty, "stick-2: the settings are no longer pending");
  CHECK(!exists(stick, "MDJ/mdj_settings.txt"),
        "stick-2: the settings file was written on a stick whose MDJ/ is not durable");
  /* another change, a minute, the shutdown's flush */
  change_setting(a);
  n = device_loop(a, 60, t, 8);
  app_settings_flush(a);
  CHECK(n == 0 && log_lines(MSG) - l0 == 3,
        "stick-2: tried again after the third failure on the same mount (%d flush(es), %ld lines)", n,
        log_lines(MSG) - l0);
  /* pulled, put back: the settings reloaded */
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl > 0 && a->usb.stick_present && !a->cfg.set.dirty,
        "stick-2: the re-insert did not mount the stick (%d) or left the settings dirty", nl);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(n == 3 && log_lines(MSG) - l0 == 6, "stick-2: %d flush(es), %ld lines after the re-insert, want 3 and 6", n,
        log_lines(MSG) - l0);
  unsetenv("MDJ_SIM_FSYNC_FAIL"); /* MDJ/ can be made durable now */
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  change_setting(a);
  n = device_loop(a, 30, t, 8);
  CHECK(n == 1 && !a->cfg.set.dirty && exists(stick, "MDJ/mdj_settings.txt"),
        "stick-2: a stick that can be written: %d flush(es), dirty %d, file %s", n, a->cfg.set.dirty,
        exists(stick, "MDJ/mdj_settings.txt") ? "there" : "missing");

  /* 4. the eighth review's stick-2: a write that fails once MDJ/ IS durable. On a write-protected stick that already
   *    holds MDJ/ the read-write remount fails (EACCES on the unit's kernel), the mkdir of MDJ/ returns EEXIST (not
   *    EROFS: 2.6.31 sys_mkdirat answers before mnt_want_write) and an fsync of a folder on a read-only mount succeeds
   *    — so, while that failure was dropped (before this round), app_mdj_dir said durable and the tries, the log and
   *    the toast could only come from the write itself. Before this round the change was dropped with one log line: no
   *    toast, no back-off, every settings change for the rest of the session silently lost. Two shapes, both the sim's:
   *    MDJ/mdj_settings.txt.tmp as a folder (mdj_tmp_open fails EISDIR, as a full or damaged stick fails), and
   *    MDJ_SIM_RWFAIL=EROFS (the stick cannot be made writable at all, which the sim's own remount cannot do; the errno
   *    is not the unit's for that stick: 11). */
  const char *WMSG = "settings: could not write", *RWMSG = "settings: the stick cannot be made writable";
  long tz = log_lines("toast: USB WRITE ERROR: SETTINGS NOT SAVED");
  mk(stick, "MDJ/mdj_settings.txt.tmp"); /* the temp file's name is a folder: the open fails */
  /* a mount of its own: three tries again */
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl > 0 && !a->cfg.set.dirty, "stick-2: the re-insert did not mount the stick (%d) or left the settings dirty",
        nl);
  long w0 = log_lines(WMSG);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(n == 3, "stick-2: %d settings flush(es) in 120 s with the write itself failing, want 3", n);
  for (int i = 1; i < n && i < 8; i++)
    CHECK(t[i] - t[i - 1] >= 9900000, "stick-2: failed writes %d and %d only %.3f s apart", i, i + 1,
          (t[i] - t[i - 1]) / 1e6);
  CHECK(log_lines(WMSG) - w0 == 3, "stick-2: %ld log line(s) for the failed writes, want 3", log_lines(WMSG) - w0);
  CHECK(log_lines("(Is a directory): settings stay pending (try 3 of 3; not again until the stick is mounted again)") ==
            1,
        "stick-2: the failed write's give-up is not logged once with its reason");
  CHECK(!strcmp(a->ui.toast, "USB WRITE ERROR: SETTINGS NOT SAVED"),
        "stick-2: the screen was not told of the failed write (toast '%s')", a->ui.toast);
  CHECK(log_lines("toast: USB WRITE ERROR: SETTINGS NOT SAVED") - tz == 1,
        "stick-2: %ld toast(s) for the mount whose write failed, want 1",
        log_lines("toast: USB WRITE ERROR: SETTINGS NOT SAVED") - tz);
  CHECK(a->cfg.set.dirty, "stick-2: the failed write dropped the change instead of leaving it pending");
  /* another change, a minute, the shutdown's flush */
  change_setting(a);
  n = device_loop(a, 60, t, 8);
  app_settings_flush(a);
  CHECK(n == 0 && log_lines(WMSG) - w0 == 3,
        "stick-2: tried again after the third failed write on the same mount (%d flush(es), %ld lines)", n,
        log_lines(WMSG) - w0);

  /* 5. the eighth review's stick-1: the long-EJECT remount (cdmp_supervisor's `umount -l /tmp/0`, Addendum 42) mounts
   *    the stick again, which is what the give-up above says re-arms the back-off ("not again until the stick is
   *    mounted again", a line the gate pins). It touched none of that state before this round, and the main loop calls
   *    app_mount_stick only when the library is gone, so nothing re-armed it for the rest of the power-on. The pending
   *    change must survive the remount. */
  /* the main loop's long-EJECT branch needs a device name */
  snprintf(a->usb.stick_dev, sizeof a->usb.stick_dev, "/dev/sim");
  long m0 = log_lines("had vanished (long-EJECT umount?): mounted again");
  app_stick_remount(a);
  CHECK(log_lines("had vanished (long-EJECT umount?): mounted again") - m0 == 1,
        "stick-1: the remount is not logged once");
  CHECK(a->cfg.set.dirty && a->nav.have_lib && a->usb.stick_present,
        "stick-1: the remount dropped the pending change (dirty %d), the library or the stick", a->cfg.set.dirty);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(
      n == 3 && log_lines(WMSG) - w0 == 6,
      "stick-1: %d flush(es) and %ld line(s) after the long-EJECT remount, want 3 and 6: the back-off was not re-armed",
      n, log_lines(WMSG) - w0);

  /* 6. stick-2's own state: the stick cannot be made writable, and app_stick_rw's result is no longer dropped (EROFS on
   *    the read-write remount itself, which makes both halves of the READ-ONLY toast's condition true at once: 11 pins
   *    each alone) */
  char rwfail[16];
  snprintf(rwfail, sizeof rwfail, "%d", EROFS);
  setenv("MDJ_SIM_RWFAIL", rwfail, 1);
  app_stick_remount(a);
  long r0 = log_lines(RWMSG), q0 = log_lines("remount rw ");
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(n == 3 && log_lines(RWMSG) - r0 == 3,
        "stick-2: %d flush(es) and %ld line(s) on a stick that cannot be made writable, want 3 and 3", n,
        log_lines(RWMSG) - r0);
  CHECK(log_lines("remount rw ") - q0 == 3, "stick-2: %ld log line(s) from the failed read-write remount, want 3",
        log_lines("remount rw ") - q0);
  CHECK(!strcmp(a->ui.toast, "USB READ-ONLY: SETTINGS NOT SAVED"),
        "stick-2: a stick that cannot be made writable was not said to be read-only (toast '%s')", a->ui.toast);
  CHECK(log_lines(WMSG) - w0 == 6,
        "stick-2: the write was tried although the stick could not be made writable (%ld lines)", log_lines(WMSG) - w0);
  CHECK(a->cfg.set.dirty, "stick-2: the change was dropped on a stick that cannot be made writable");
  unsetenv("MDJ_SIM_RWFAIL");

  /* 7. and it recovers: the folder gone from the temp file's name, a remount, and the same pending change is written */
  rm_rel(stick, "MDJ/mdj_settings.txt.tmp");
  rm_rel(stick, "MDJ/mdj_settings.txt");
  app_stick_remount(a);
  n = device_loop(a, 30, t, 8);
  CHECK(
      n == 1 && !a->cfg.set.dirty && exists(stick, "MDJ/mdj_settings.txt"),
      "stick-1: the change pending through the failures was not written after the remount (%d flush(es), dirty %d, file %s)",
      n, a->cfg.set.dirty, exists(stick, "MDJ/mdj_settings.txt") ? "there" : "missing");

  /* the fix-up round of this review: the reason each try gives must be the real one. A settings file that is NOT the
   * player's own (a NUL byte here, as UTF-16 and RTF carry) is refused by mdj_settings_save, which logs that reason
   * itself and reports no errno — so the try named "Input/output error", an errno that never happened. The three tries
   * and the toast still belong: the owner's settings are not being saved. The file is left byte for byte (verify.sh's
   * cuewrite.fails_safe). */
  const char *NOTOURS = "not overwritten: it is not text the player reads";
  const char junk[9] = {'z', 'o', 'o', 'm', '=', '1', '\n', 0, '\n'};
  write_file(stick, "MDJ/mdj_settings.txt", junk, sizeof junk);
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl > 0 && a->cfg.set.unreadable && !a->cfg.set.dirty,
        "not ours: the re-insert did not mount (%d) or did not refuse the settings file (unreadable %d, dirty %d)", nl,
        a->cfg.set.unreadable, a->cfg.set.dirty);
  /* the errno the save does not have (musl and glibc word it differently) */
  char io[128];
  snprintf(io, sizeof io, "(%s): settings stay pending", strerror(EIO));
  long u0 = log_lines(NOTOURS), io0 = log_lines(io);
  w0 = log_lines(WMSG);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(n == 3 && log_lines(WMSG) - w0 == 3 && log_lines(NOTOURS) - u0 == 3,
        "not ours: %d try/tries, %ld log line(s), %ld refusal(s), want 3, 3 and 3", n, log_lines(WMSG) - w0,
        log_lines(NOTOURS) - u0);
  CHECK(
      log_lines(
          "(the reason is in the line above): settings stay pending (try 3 of 3; not again until the stick is mounted again)") ==
          1,
      "not ours: the try with no errno does not point at the reason logged above it");
  CHECK(log_lines(io) == io0, "not ours: a try named an errno that never happened (%s)", strerror(EIO));
  CHECK(!strcmp(a->ui.toast, "USB WRITE ERROR: SETTINGS NOT SAVED") && a->cfg.set.dirty,
        "not ours: the screen was not told (toast '%s') or the change was dropped (dirty %d)", a->ui.toast,
        a->cfg.set.dirty);
  CHECK(file_is(stick, "MDJ/mdj_settings.txt", junk, sizeof junk) && !exists(stick, "MDJ/mdj_settings.txt.tmp"),
        "not ours: the file was written to, or a temp file was left beside it");

  /* a mount that keeps vanishing: the main loop calls app_stick_remount once a second for as long as our mount is gone,
   * and each call re-arms the three tries. The re-arm may only bring the main loop's 2 s debounce nearer, never put it
   * off: moving it to `now` at every remount held a pending change out of reach for as long as the mount flapped, so it
   * was neither written nor said to be unwritten. While the write keeps failing, each mount starts the three tries
   * again, so the owner is told once per three tries and not once a mount (FINDINGS §1.2's limits). */
  rm_rel(stick, "MDJ/mdj_settings.txt");
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl > 0 && !a->cfg.set.dirty && !a->cfg.set.unreadable,
        "flapping mount: the re-insert did not mount (%d), left the settings dirty or still refused the file", nl);
  change_setting(a);
  n = device_loop_remount(a, 60, 1000000);
  CHECK(n == 1 && !a->cfg.set.dirty && exists(stick, "MDJ/mdj_settings.txt"),
        "flapping mount: the pending change was not written (%d flush(es), dirty %d, file %s)", n, a->cfg.set.dirty,
        exists(stick, "MDJ/mdj_settings.txt") ? "there" : "missing");
  setenv("MDJ_SIM_RWFAIL", rwfail, 1);
  long r1 = log_lines(RWMSG), tr = log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED");
  change_setting(a);
  n = device_loop_remount(a, 60, 1000000);
  CHECK(n >= 10 && log_lines(RWMSG) - r1 == n, "flapping mount with a failing write: %d try/tries, %ld log line(s)", n,
        log_lines(RWMSG) - r1);
  CHECK(
      log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED") - tr == 0 && a->cfg.set.dirty,
      "flapping mount: %ld toast(s) (each mount starts the three tries again, so the third is not reached) or the change dropped (dirty %d)",
      log_lines("toast: USB READ-ONLY: SETTINGS NOT SAVED") - tr, a->cfg.set.dirty);
  unsetenv("MDJ_SIM_RWFAIL");

  /* the residue the eighth review's stick-1 left, pinned so FINDINGS §1.2 can state it: a re-insert whose library does
   * NOT load returns from app_mount_stick before the settings reload, so it does not re-arm the three tries. It costs
   * nothing — such a mount never makes the stick writable (stick_write stays 0 from app_stick_gone), so
   * app_settings_flush returns at its guard and nothing is written, tried or logged — and a mount that does load its
   * library re-arms them. If that is ever changed, the give-up's log line, FINDINGS §1.2 and the §14 row have to say
   * so. */
  /* (the player's own size: no truncation to warn about) */
  char nolib[sizeof a->usb.stick];
  snprintf(nolib, sizeof nolib, "%s/nolib", work);
  mkdir(nolib, 0755);
  char good[sizeof a->usb.stick];
  snprintf(good, sizeof good, "%s", a->usb.stick);
  setenv("MDJ_SIM_RWFAIL", rwfail, 1);
  long r2 = log_lines(RWMSG);
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(nl > 0 && n == 3 && log_lines(RWMSG) - r2 == 3 && a->cfg.set.dirty,
        "no library: the three tries before it: mount %d, %d flush(es), %ld line(s), dirty %d", nl, n,
        log_lines(RWMSG) - r2, a->cfg.set.dirty);
  app_stick_gone(a);
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", nolib);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl < 0 && !a->nav.have_lib && !a->usb.stick_write,
        "no library: a stick with no rekordbox export mounted a library (%d) or left the stick writable (%d)", nl,
        a->usb.stick_write);
  long r3 = log_lines(RWMSG);
  n = device_loop(a, 120, t, 8);
  a->usb.stick_write = 1; /* as a mount that loaded a library would have (the device sets it there only) */
  n += device_loop(a, 120, t, 8);
  CHECK(
      n == 0 && log_lines(RWMSG) - r3 == 0 && a->cfg.set.dirty && !exists(nolib, "MDJ"),
      "no library: %d flush(es), %ld line(s), dirty %d, MDJ/ %s — that re-insert re-armed the three tries (then FINDINGS §1.2 and the §14 row must say so)",
      n, log_lines(RWMSG) - r3, a->cfg.set.dirty, exists(nolib, "MDJ") ? "made" : "not made");
  snprintf(a->usb.stick, sizeof a->usb.stick, "%s", good);
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  CHECK(
      nl > 0 && n == 3 && log_lines(RWMSG) - r3 == 3,
      "no library: a mount that loads its library did not re-arm the three tries (mount %d, %d flush(es), %ld line(s))",
      nl, n, log_lines(RWMSG) - r3);
  unsetenv("MDJ_SIM_RWFAIL");

  /* app_stick_remount's other arm: the device will not mount again, so the stick is treated as removed
   * (app_stick_gone). In a sim the stick's own USB state answers the mount attempt, as app_stick_probe's sim branch
   * always did — before the fix-up round every sim remount was taken as a success, so no leg could reach this arm at
   * all. */
  long g0 = log_lines("will not mount again: treated as removed");
  a->simu.sim_usb_absent = 1;
  app_stick_remount(a);
  CHECK(log_lines("will not mount again: treated as removed") - g0 == 1,
        "a remount that cannot mount again is not logged once");
  CHECK(!a->usb.stick_present && !a->nav.have_lib && !strcmp(a->ui.toast, "USB REMOVED"),
        "a remount that cannot mount again did not treat the stick as removed (present %d, library %d, toast '%s')",
        a->usb.stick_present, a->nav.have_lib, a->ui.toast);
  free_app(a);
}

/* 11. the ninth review's stick-3: the READ-ONLY toast's two real arms, each alone (the header). A stick of its own, so
 *     the NTFS stick starts as the unit's would: no MDJ/ on it. A fresh mount for each arm: three tries each. */
static void readonly_part(const char *stick, const char *work) {
  const char *RO = "toast: USB READ-ONLY: SETTINGS NOT SAVED", *WE = "toast: USB WRITE ERROR: SETTINGS NOT SAVED";
  int64_t t[8];
  char s[600], lnk[700], why[160];
  snprintf(s, sizeof s, "%s/ro", work);
  mkdir(s, 0755);
  mk(s, "PIONEER");
  mk(s, "PIONEER/rekordbox");
  /* STICK's export itself */
  snprintf(lnk, sizeof lnk, "%s/PIONEER/rekordbox/export.pdb", stick);
  char *pdb = realpath(lnk, 0);
  snprintf(lnk, sizeof lnk, "%s/PIONEER/rekordbox/export.pdb", s);
  CHECK(pdb && symlink(pdb, lnk) == 0, "stick-3: no export linked into the read-only stick (%s)", strerror(errno));
  free(pdb);
  app_t *a = new_app(s);
  a->simu.sim_now_us = mdj_now_us();
  /* the `ro` half: a write-protected stick, whose read-write remount the unit's kernel refuses with EACCES (13), not
   * EROFS */
  char acc[16];
  snprintf(acc, sizeof acc, "%d", EACCES);
  setenv("MDJ_SIM_RWFAIL", acc, 1);
  int nl = app_mount_stick(a);
  CHECK(nl > 0 && a->usb.stick_present && a->usb.stick_write,
        "stick-3: the read-only stick %s did not mount with its library (%d)", s, nl);
  snprintf(why, sizeof why, "settings: the stick cannot be made writable (%s)", strerror(EACCES));
  long w0 = log_lines(why), q0 = log_lines("remount rw "), r0 = log_lines(RO), e0 = log_lines(WE);
  change_setting(a);
  int n = device_loop(a, 120, t, 8);
  CHECK(
      n == 3 && log_lines(why) - w0 == 3 && log_lines("remount rw ") - q0 == 3,
      "stick-3: a write-protected stick (EACCES): %d flush(es), %ld '%s' line(s), %ld failed remount(s), want 3, 3 and 3",
      n, log_lines(why) - w0, why, log_lines("remount rw ") - q0);
  CHECK(
      !strcmp(a->ui.toast, "USB READ-ONLY: SETTINGS NOT SAVED") && log_lines(RO) - r0 == 1 && log_lines(WE) - e0 == 0,
      "stick-3: a write-protected stick (its read-write remount fails EACCES on the unit's kernel) was not said to be read-only (toast '%s'; %ld READ-ONLY, %ld WRITE ERROR)",
      a->ui.toast, log_lines(RO) - r0, log_lines(WE) - e0);
  CHECK(a->cfg.set.dirty && !exists(s, "MDJ"),
        "stick-3: a write-protected stick: the change dropped (dirty %d) or MDJ/ made", a->cfg.set.dirty);
  unsetenv("MDJ_SIM_RWFAIL");
  /* the `e==EROFS` half: NTFS, whose read-write remount succeeds and leaves it read-only, so the mkdir of MDJ/ fails
   * EROFS */
  /* a mount of its own: three tries again */
  app_stick_gone(a);
  a->simu.sim_usb_absent = 0;
  nl = app_mount_stick(a);
  CHECK(nl > 0 && !a->cfg.set.dirty, "stick-3: the re-insert did not mount the stick (%d) or left the settings dirty",
        nl);
  snprintf(why, sizeof why, "settings: MDJ/ could not be made durable on the stick (%s)", strerror(EROFS));
  w0 = log_lines(why);
  q0 = log_lines("remount rw ");
  r0 = log_lines(RO);
  e0 = log_lines(WE);
  sw_mount_ro = 1;
  change_setting(a);
  n = device_loop(a, 120, t, 8);
  sw_mount_ro = 0;
  CHECK(
      n == 3 && log_lines(why) - w0 == 3 && log_lines("remount rw ") - q0 == 0,
      "stick-3: NTFS (the remount succeeds, the mkdir of MDJ/ fails EROFS): %d flush(es), %ld '%s' line(s), %ld failed remount(s), want 3, 3 and 0",
      n, log_lines(why) - w0, why, log_lines("remount rw ") - q0);
  CHECK(
      !strcmp(a->ui.toast, "USB READ-ONLY: SETTINGS NOT SAVED") && log_lines(RO) - r0 == 1 && log_lines(WE) - e0 == 0,
      "stick-3: an NTFS stick (its read-write remount succeeds and leaves it read-only on the unit's kernel) was not said to be read-only (toast '%s'; %ld READ-ONLY, %ld WRITE ERROR)",
      a->ui.toast, log_lines(RO) - r0, log_lines(WE) - e0);
  CHECK(a->cfg.set.dirty && !exists(s, "MDJ"), "stick-3: an NTFS stick: the change dropped (dirty %d) or MDJ/ made",
        a->cfg.set.dirty);
  free_app(a);
}

/* one player start on `stick` with its MDJ_DIAG: app_diag */
static app_t *diag_boot(const char *stick, const char *fail) {
  if (fail)
    setenv("MDJ_SIM_FSYNC_FAIL", fail, 1);
  else
    unsetenv("MDJ_SIM_FSYNC_FAIL");
  /* the unit's mount walk: the first partition that mounts */
  app_t *a = new_app(stick);
  a->usb.stick_present = 1;
  mdj_fb_t fb;
  memset(&fb, 0, sizeof fb);
  fb.w = 480;
  fb.h = 272;
  fb.bpp = 16;
  fb.stride = 960;
  fb.pages = 1;
  fb.len = 480 * 272 * 2;
  fb.mem = calloc(fb.len, 1);
  fb.fd = -1;
  a->ui.fb = fb;
  a->ui.have_fb = 1;
  app_diag(a, -1);
  unsetenv("MDJ_SIM_FSYNC_FAIL");
  return a;
}

static int drawn(const app_t *a) {
  for (size_t i = 0; i < a->ui.fb.len; i++)
    if (a->ui.fb.mem[i])
      return 1;
  return 0;
}

static void diag_part(const char *work) {
  char np[600], s[600];
  snprintf(np, sizeof np, "%s/nopioneer", work);
  mkdir(np, 0755);
  touch_file(np, "MDJ_DIAG");
  for (int boot = 1; boot <= 2; boot++) {
    app_t *a = diag_boot(np, 0);
    CHECK(!exists(np, "MDJ"), "stick-4: boot %d made MDJ/ on a stick without PIONEER/", boot);
    CHECK(exists(np, "MDJ_DIAG"), "stick-4: boot %d consumed MDJ_DIAG without writing the diagnostics", boot);
    CHECK(drawn(a), "stick-4: boot %d drew nothing on the screen", boot);
    free_app(a);
  }
  CHECK(log_lines("diag: no PIONEER/ on the stick: the diagnostics need a stick with a rekordbox export") == 2,
        "stick-4: the refusal is not logged once a boot");
  static const char *lv[] = {"3", "2", "1"}, *made[] = {"MDJ", "MDJ/diag", "MDJ/diag/0"},
                    *not_made[] = {"MDJ/diag", "MDJ/diag/0", "MDJ/diag/0/MDJ_DIAG.done"};
  for (int i = 0; i < 3; i++) { /* stick-1: the stop at each level */
    snprintf(s, sizeof s, "%s/fail%s", work, lv[i]);
    mkdir(s, 0755);
    mk(s, "PIONEER");
    touch_file(s, "MDJ_DIAG");
    app_t *a = diag_boot(s, lv[i]);
    char want[700];
    snprintf(want, sizeof want, "diag: %s/%s could not be made durable", s, made[i]);
    CHECK(log_lines(want) == 1, "stick-1: MDJ_SIM_FSYNC_FAIL=%s: '%s' not logged", lv[i], want);
    CHECK(exists(s, made[i]) && empty_dir(s, made[i]) && !exists(s, not_made[i]),
          "stick-1: MDJ_SIM_FSYNC_FAIL=%s: %s not made and empty, or %s made", lv[i], made[i], not_made[i]);
    CHECK(exists(s, "MDJ_DIAG"), "stick-1: MDJ_SIM_FSYNC_FAIL=%s: MDJ_DIAG consumed", lv[i]);
    CHECK(
        drawn(a),
        "stick-3: MDJ_SIM_FSYNC_FAIL=%s: the refusal drew nothing on the screen (MDJ_DIAG is the first boot with no serial console)",
        lv[i]);
    free_app(a);
  }
  /* stick-3: the diag's other refusal, the mkdir of a level. A file where MDJ/ should be makes the mkdir of MDJ/diag
   * fail (ENOTDIR) however the test is run — a read-only stick would need a mount, and the gate runs as root. */
  snprintf(s, sizeof s, "%s/nomkdir", work);
  mkdir(s, 0755);
  mk(s, "PIONEER");
  touch_file(s, "MDJ_DIAG");
  touch_file(s, "MDJ");
  {
    app_t *a = diag_boot(s, 0);
    char want[700];
    snprintf(want, sizeof want, "diag: cannot create %s/MDJ/diag: ", s);
    CHECK(log_lines(want) == 1, "stick-3: the refused mkdir is not logged once ('%s')", want);
    CHECK(drawn(a),
          "stick-3: the refused mkdir drew nothing on the screen (MDJ_DIAG is the first boot with no serial console)");
    CHECK(exists(s, "MDJ_DIAG") && !exists(s, "MDJ/diag"),
          "stick-3: the refused mkdir consumed MDJ_DIAG or made MDJ/diag");
    free_app(a);
  }
  snprintf(s, sizeof s, "%s/ok", work);
  mkdir(s, 0755);
  mk(s, "PIONEER");
  touch_file(s, "MDJ_DIAG");
  free_app(diag_boot(s, 0));
  CHECK(exists(s, "MDJ/diag/0/MDJ_DIAG.done") && exists(s, "MDJ/diag/0/report.txt") && !exists(s, "MDJ_DIAG"),
        "stick-1: the diag did not write MDJ/diag/0 and consume MDJ_DIAG");
  touch_file(s, "MDJ_DIAG");
  free_app(diag_boot(s, 0));
  CHECK(exists(s, "MDJ/diag/1/MDJ_DIAG.done") && !exists(s, "MDJ/diag/2"),
        "stick-1: a second session did not write MDJ/diag/1");
}

int main(int argc, char **argv) {
  if (argc != 4) {
    fprintf(stderr, "usage: stickwrite_test STICK WORKDIR LOG\n");
    return 2;
  }
  g_log = argv[3];
  if (!freopen(g_log, "w", stderr)) {
    perror(g_log);
    return 2;
  }
  setvbuf(stderr, 0, _IONBF, 0);
  settings_part(argv[1], argv[2]);
  readonly_part(argv[1], argv[2]);
  diag_part(argv[2]);
  if (fails)
    return verdict();
  printf("PASSED\n"); /* verify.sh asks for this line */
  return 0;
}
