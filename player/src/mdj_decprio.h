/* mdj_decprio.h — the decoder thread's priority (FINDINGS Addendum 75, test player 4).
 * The decoder fills the PCM window (mdj_pcm.h) around the playhead: 39 s ahead after a load, 20 s behind and 39 s ahead after a far
 * jump, seconds of CPU at a time (Addendum 29: 0.74 G and 1.1 G instructions). Until test player 4 it ran at nice 10 throughout, below
 * the main loop, so those long fills yield to the screen and the input. But at nice 10 any ordinary thread that wants the core takes
 * it: the kernel weighs nice 10 at 110 against 1024 for nice 0, so one busy nice-0 thread leaves the decoder a tenth of the core and two
 * leave it a twentieth. On the third test player the beat thread never slept and the main loop drew: the decoder got 6 % of the core,
 * where an MP3 at 1x needs 5-15 % (Addenda 29 and 54: 16-23 M instructions a second, at 1-2 cycles each), the window ran dry and the
 * sound stuttered (renice 19 on the beat thread stopped it).
 * Now its priority follows what it has decoded:
 *   - urgent (mdj_dec_urgent): a re-centre pending, the playhead outside what is decoded (short of the track's end), or less than
 *     ahead_lo (4 s) decoded ahead of the playhead where the track goes on, or less than behind_lo (7 s) behind it where the margin allows
 *     and the window has room or the playhead moves backwards (mdj_pcm_fill_step then makes the room) — the near margins (2 s) and what
 *     mdj_pcm_fill_step fills next, since test player 6d (DECISIONS Q185; FINDINGS Addendum 81 §3; until then the near margins alone, once
 *     urgent until 3 s ahead) — and, once urgent, until ahead_hi (4.5 s) is decoded ahead, the forward run's end:
 *     nice MDJ_DEC_NICE_URGENT, -5 (weight 3121). That outweighs any three nice-0 threads together: one busy ordinary thread can take
 *     at most a quarter of the core from it, all four of the player's (the main loop, the beat thread, the LINK file server, the library
 *     job) at most 57 %, still leaving it four times an MP3's need; and the main loop keeps a quarter of what it competes for, about
 *     what it uses (27 % of the core on the unit, test player 3's session), so the screen goes on through the refill;
 *   - otherwise nice MDJ_DEC_NICE_BG, 10, as before: the long fill (the behind margin's last 13 s, the 35 s ahead after it) yields to
 *     the screen and the input.
 * Since test player 6f (DECISIONS Q203) the rule is one of three, switched while the player runs (mdj_dec_urgent_rule, below: A, the above
 * and the default; B, urgent for what playback needs; N, the near margins), so that one session compares them frame by frame. Since test
 * player 6f2 (DECISIONS Q217, which changes Q212's B as the default) a fourth, U, the default: urgent only while a re-centre is pending, the
 * playhead is outside the window, or less than 1 s is decoded ahead (once urgent, until 1.5 s); nothing behind, also not moving back (but
 * for the deck's transport playing backwards since its check: below).
 * Since test player 6f's check (its M1, FINDINGS Addendum 85 §11) the urgency takes effect at once when a re-centre is asked for: the
 * decoder judges its level only between steps, and a long step at nice 10 (a back-fill chunk with its seek) running when a far jump came
 * held the re-centre past a hot cue's 0.544 s pre-roll beside a busy ordinary thread. So the main loop, every pass (about 2 ms), raises the
 * decoder thread's level itself while a re-centre is pending or the playhead is outside what is decoded short of the track's end (every
 * rule's first clause) and the decoder is at its background level (mdj_decprio_kick); the step in flight goes on at nice -5, and the
 * decoder's next judgement (mdj_decprio_update) takes over: the rule's answer, the kick undone if it says not urgent. No lock is taken.
 * Under rule U the kick also covers its own third clause, less than 1 s decoded ahead (test player 6f2; the jump study's U1); under A, B
 * and N it stays 6f's.
 * Since test player 6f2's check (its M1; Sander's decision of 2026-12-06, DECISIONS Q221: "While the music plays backwards (REV or search
 * back), prepare the sound behind in a hurry again, as today. Backspins stay as you chose") rule U is urgent behind too while the deck's
 * transport plays the track backwards — DIRECTION REV, or SEARCH scanning back (mdj_deck_back: never the platter, touched or coasting) —
 * as B is while the playhead moves back: under behind_lo (7 s) decoded behind where more of the track lies behind. The main loop says so
 * (`back`, once a pass, under the deck lock); the decoder reads it at its next judgement (the kick does not cover it: not needed on the
 * model, mdj_decprio_kick). Without it, under U the decoder kept its background level through reverse play; beside one busy ordinary thread
 * it gets about a tenth of the core, reverse decoding needs about a fifth at 1x, and REV went silent for seconds where B and A played on
 * (the check's model).
 * Not real-time (SCHED_FIFO): the decoder allocates (a pre-roll buffer, a reopened file), and a real-time thread spinning on zig's
 * malloc lock behind an ordinary holder would hold every ordinary thread off until the RT throttle, and spend the RT budget the audio
 * thread needs (SAFETY D5). A nice value below 0 needs root (CAP_SYS_NICE in the first user namespace), which the player has on the unit;
 * elsewhere the call fails and the thread stays where it was (the sim pumps its decoder itself). Two syscalls an urgent stretch
 * (setpriority, 97, in 2.6.31's table), none between; a kick one more. tests/decprio_test.c. */
#ifndef MDJ_DECPRIO_H
#define MDJ_DECPRIO_H
#include <stdint.h>
#include <errno.h>
#include <fcntl.h>
#include <unistd.h>
#include <sys/stat.h>
#include <sys/resource.h>
#ifndef MDJ_DEC_NICE_URGENT
#define MDJ_DEC_NICE_URGENT (-5)
#endif
#define MDJ_DEC_NICE_BG 10
#ifndef MDJ_DEC_SETPRIO
#define MDJ_DEC_SETPRIO(tid,nice) setpriority(PRIO_PROCESS,(id_t)(tid),(nice))   /* (tests/decprio_test.c records the calls) */
#endif
#define MDJ_DEC_BACKROOM (8*1152)         /* the room a back-fill step needs in the window (mdj_pcm.h's MDJ_PCM_BACKCHUNK MP3 frames) */
/* 1 while the decoder is short of ahead_lo ahead or behind_lo behind (the window's fields as mdj_pcm_t holds them, read without a lock: a
 * hint; rev: the window's own reading of the playhead's direction); was: the last answer (the hysteresis ahead, up to ahead_hi) */
static inline int mdj_dec_urgent(int seek_req,uint32_t want,uint32_t base,uint32_t len,uint32_t total,uint32_t ahead_lo,uint32_t ahead_hi,uint32_t behind_lo,
                                 uint32_t keep_behind,uint32_t cap,int rev,int was){
  if(seek_req) return 1;
  uint32_t top=base+len;
  if(want<base||(want>=top&&top<total)) return 1;                                      /* outside what is decoded: silence now or next */
  if(want>=top) return 0;                                                              /* parked at the track's end */
  uint32_t ahead=top-want, behind=want-base, floor=want>keep_behind?want-keep_behind:0;
  if(top<total&&ahead<(was?ahead_hi:ahead_lo)) return 1;
  return base>floor&&behind<behind_lo&&(len+MDJ_DEC_BACKROOM<=cap||rev); }
/* The rules (test player 6f; Sander's decision of 2026-12-01, DECISIONS Q203: "a switch between today's priority and 'priority only for
 * what playback needs', compared frame by frame in one session"; the jump study's options A, B and N, work/ux_backspin/REPORT.md §2.3, outside
 * the tree; since test player 6f2 U, DECISIONS Q217). The fill order (mdj_pcm.h) is the same under each: only who waits for whom changes.
 *   MDJ_DEC_RULE_U  (test player 6f2; Sander's decision of 2026-12-04, DECISIONS Q217: "your idea (hurry only while under 1 s of sound is ready
 *                   ahead)", the jump study's U1, work/jump_screen/REPORT.md, outside the tree) urgent only while a re-centre is pending,
 *                   the playhead is outside what is decoded, or less than half the near margin (1 s) is decoded ahead where the track goes
 *                   on (once urgent, until three quarters of it, 1.5 s); behind only while the deck's transport plays backwards (back: REV,
 *                   SEARCH back; since the check's M1, DECISIONS Q221), B's clause moving back: under behind_lo (7 s) where more of the track
 *                   lies behind — never for the platter (a backspin, touched or coasting: nothing behind, as Q217 had it). The default since
 *                   6f2 (Q217 changes Q212's B), and the rule while /tmp/mdj_urgency is absent (mdj_player.c): 0, a zeroed struct's
 *   MDJ_DEC_RULE_A  6f's default, mdj_dec_urgent above (test player 6d, DECISIONS Q183, Q185): to 4 s ahead (once urgent to 4.5 s) and 7 s
 *                   behind
 *   MDJ_DEC_RULE_B  urgent only for what playback needs: a re-centre pending, the playhead outside what is decoded, under 4 s ahead (once
 *                   urgent to 4.5 s), or under the near margin (2 s) behind; 7 s behind only while the playhead moves backwards (the
 *                   platter turned back: the backspin itself keeps A's urgency). One clause of A's: behind < (rev ? behind_lo : near)
 *   MDJ_DEC_RULE_N  the near margins only: test player 6c's rule (under 2 s ahead, once urgent to 3 s; under 2 s behind where the window
 *                   has room), with 6d's fill order
 * near: the window's near margin (2 s; 0 takes rule A: U, B and N need it); back: the deck's transport plays backwards (rule U's alone: A, B
 * and N never read it) */
enum { MDJ_DEC_RULE_U=0, MDJ_DEC_RULE_A=1, MDJ_DEC_RULE_B=2, MDJ_DEC_RULE_N=3 };
static inline int mdj_dec_urgent_rule(int rule,int seek_req,uint32_t want,uint32_t base,uint32_t len,uint32_t total,uint32_t ahead_lo,uint32_t ahead_hi,
                                      uint32_t behind_lo,uint32_t near,uint32_t keep_behind,uint32_t cap,int rev,int back,int was){
  if(rule==MDJ_DEC_RULE_A||(unsigned)rule>MDJ_DEC_RULE_N||!near) return mdj_dec_urgent(seek_req,want,base,len,total,ahead_lo,ahead_hi,behind_lo,keep_behind,cap,rev,was);
  if(seek_req) return 1;
  uint32_t top=base+len;
  if(want<base||(want>=top&&top<total)) return 1;                                      /* outside what is decoded: silence now or next */
  if(want>=top) return 0;                                                              /* parked at the track's end */
  uint32_t ahead=top-want, behind=want-base, floor=want>keep_behind?want-keep_behind:0;
  if(rule==MDJ_DEC_RULE_U) return (top<total&&ahead<(was?near/4*3:near/2))||(back&&base>floor&&behind<behind_lo);   /* (U: behind only while the
                                                                                    * transport plays back, Q221: B's clause with the playhead moving back; the
                                                                                    * fill step reads the direction itself and makes the room, as for B) */
  if(rule==MDJ_DEC_RULE_N){ if(top<total&&ahead<near+(was?near/2:0)) return 1; return base>floor&&behind<near&&len+MDJ_DEC_BACKROOM<=cap; }
  if(top<total&&ahead<(was?ahead_hi:ahead_lo)) return 1;
  return base>floor&&behind<(rev?behind_lo:near)&&(len+MDJ_DEC_BACKROOM<=cap||rev); }
static inline int mdj_dec_nice(int urgent){ return urgent?MDJ_DEC_NICE_URGENT:MDJ_DEC_NICE_BG; }
/* the decoder thread's state: its id, the last answer, how many urgent stretches (written by that thread, read with __atomic; it counts
 * on across the decoder threads of a run: zero the struct once); since test player 6f the rule (MDJ_DEC_RULE_*: the main loop's, written
 * and read with __atomic, kept across loads) and the window's near margin (the decoder thread's, set as it starts; since 6f2 the main loop's
 * kick reads it too, for rule U); since its check (M1)
 * the kicks (the main loop's count of its raises) and the last count the decoder thread judged after (its own); since test player 6f2's
 * check (its M1, DECISIONS Q221) back, 1 while the deck's transport plays the track backwards (mdj_deck_back: the main loop's, once a pass,
 * written and read with __atomic; rule U's alone). tid: 0 while no decoder thread runs (the main loop sets it 0 once it has joined one; the
 * thread publishes its own as it starts) */
typedef struct { int tid, urgent; uint32_t stretches; int rule; uint32_t near, kicks, kicks_seen; int back; } mdj_decprio_t;
static inline void mdj_decprio_init(mdj_decprio_t*s,int tid){ s->urgent=0; s->kicks_seen=__atomic_load_n(&s->kicks,__ATOMIC_RELAXED); MDJ_DEC_SETPRIO(tid,mdj_dec_nice(0));
  __atomic_store_n(&s->tid,tid,__ATOMIC_RELAXED); }                                    /* (the id last: no kick before its own nice 10) */
/* before each fill step: the priority for the window as it stands, by the rule in force, set when the answer changes — and after a kick the
 * rule's answer set again (undone when not urgent). Lowered before `urgent` says so: a kick needs `urgent` 0, so it cannot land before the
 * lowering it would then lose. Since test player 6f2 a kick not judged yet counts as urgent for the rule's hysteresis ("once urgent, until
 * 1.5 s" under U, DECISIONS Q217: a kick at 0.9 s ahead holds the decoder up to 1.5 s, as the jump study's model has it) */
static inline void mdj_decprio_update(mdj_decprio_t*s,int seek_req,uint32_t want,uint32_t base,uint32_t len,uint32_t total,uint32_t ahead_lo,uint32_t ahead_hi,
                                      uint32_t behind_lo,uint32_t keep_behind,uint32_t cap,int rev){
  uint32_t k=__atomic_load_n(&s->kicks,__ATOMIC_RELAXED);
  int u=mdj_dec_urgent_rule(__atomic_load_n(&s->rule,__ATOMIC_RELAXED),seek_req,want,base,len,total,ahead_lo,ahead_hi,behind_lo,s->near,keep_behind,cap,rev,
                            __atomic_load_n(&s->back,__ATOMIC_RELAXED),s->urgent||k!=s->kicks_seen);
  if(u==s->urgent&&(u||k==s->kicks_seen)) return;
  if(u){ if(!s->urgent) __atomic_store_n(&s->stretches,__atomic_load_n(&s->stretches,__ATOMIC_RELAXED)+1,__ATOMIC_RELAXED); __atomic_store_n(&s->urgent,1,__ATOMIC_RELAXED); MDJ_DEC_SETPRIO(s->tid,MDJ_DEC_NICE_URGENT); }
  else { MDJ_DEC_SETPRIO(s->tid,MDJ_DEC_NICE_BG); __atomic_store_n(&s->urgent,0,__ATOMIC_RELAXED); }
  __atomic_store_n(&s->kicks_seen,k,__ATOMIC_RELAXED); }
/* the main loop's, every pass (test player 6f's check, M1): a re-centre pending or the playhead outside what is decoded short of the track's
 * end — the first clause of every rule, so the decoder's next judgement is urgent too — and, under rule U (test player 6f2, DECISIONS Q217),
 * less than half the near margin (1 s) decoded ahead where the track goes on — U's own third clause — while a decoder thread runs at its
 * background level and no kick of the main loop's is still unjudged: the decoder's level raised at once (setpriority on its thread), the
 * kick counted after it. 1 when it raised it. U's clause behind while the transport plays back (DECISIONS Q221) is not kicked: on the check's
 * model of the unit's CPU a kick for it changed nothing in reverse play (REV silent in no run either way, SEARCH back within 1 %), the
 * decoder's next judgement serving it in time (test player 6f2's check, M1; FINDINGS Addendum 86 §14) */
static inline int mdj_decprio_kick(mdj_decprio_t*s,int seek_req,uint32_t want,uint32_t base,uint32_t len,uint32_t total){
  int tid=__atomic_load_n(&s->tid,__ATOMIC_RELAXED); uint32_t k=__atomic_load_n(&s->kicks,__ATOMIC_RELAXED), top=base+len, nr=__atomic_load_n(&s->near,__ATOMIC_RELAXED);
  if(tid<=0||__atomic_load_n(&s->urgent,__ATOMIC_RELAXED)||k!=__atomic_load_n(&s->kicks_seen,__ATOMIC_RELAXED)) return 0;
  if(!seek_req&&want>=base&&(want<top||top>=total)&&(__atomic_load_n(&s->rule,__ATOMIC_RELAXED)!=MDJ_DEC_RULE_U||top>=total||top-want>=nr/2)) return 0;
  MDJ_DEC_SETPRIO(tid,MDJ_DEC_NICE_URGENT); __atomic_store_n(&s->kicks,k+1,__ATOMIC_RELAXED); return 1; }
/* 1 while the decoder thread is at its urgent level: urgent by its rule, or raised by a kick it has not judged yet (the per-frame record's
 * flags, mdj_framerec.h) */
static inline int mdj_decprio_high(mdj_decprio_t*s){ return __atomic_load_n(&s->urgent,__ATOMIC_RELAXED)||__atomic_load_n(&s->kicks,__ATOMIC_RELAXED)!=__atomic_load_n(&s->kicks_seen,__ATOMIC_RELAXED); }
/* the switch (test player 6f, DECISIONS Q203): /tmp/mdj_urgency holds "<U|A|B|N> <letter>" (U since test player 6f2) — the rule, a space, and
 * a letter A-Z (a lower-case one taken as upper case) for the screen's toast, which shows the letter only, so that the rules are compared blind
 * (as test player 6b's nudge levels were); spaces, tabs and line ends after it allowed. The rule + 1 (1-4) and its letter in *letter, or 0 for
 * anything else */
static inline int mdj_dec_rule_parse(const char*b,size_t n,char*letter){
  if(n<3||b[1]!=' ') return 0;
  int r=b[0]=='U'?MDJ_DEC_RULE_U:b[0]=='A'?MDJ_DEC_RULE_A:b[0]=='B'?MDJ_DEC_RULE_B:b[0]=='N'?MDJ_DEC_RULE_N:-1; if(r<0) return 0;
  char c=b[2]; if(c>='a'&&c<='z') c=(char)(c-'a'+'A'); if(c<'A'||c>'Z') return 0;
  for(size_t i=3;i<n;i++) if(b[i]!=' '&&b[i]!='\t'&&b[i]!='\r'&&b[i]!='\n') return 0;
  if(letter) *letter=c;
  return r+1; }
/* the file read (the main loop's, about every 100 ms), as mdj_knob.h reads its calibration: opened without following a link (O_NOFOLLOW) and
 * without blocking (O_NONBLOCK: a FIFO's open does not wait), its type checked with fstat before anything reads it — a regular file only
 * (SAFETY C1: a FIFO, a device or a folder is closed unread) — and at most 15 bytes of it. The rule + 1 and its letter; 0: there but not
 * valid (ignored); -1: absent (the default: rule A in 6f, rule U since 6f2) */
static inline int mdj_dec_rule_file(const char*path,char*letter){
  int fd=open(path,O_RDONLY|O_NOFOLLOW|O_NONBLOCK|O_CLOEXEC); if(fd<0) return errno==ENOENT?-1:0;
  struct stat st; char b[16]; ssize_t n=-1;
  if(fstat(fd,&st)==0&&S_ISREG(st.st_mode)) n=read(fd,b,sizeof b);
  close(fd);
  return n>0&&n<(ssize_t)sizeof b?mdj_dec_rule_parse(b,(size_t)n,letter):0; }
#endif
