/* old_rules.h — two older rules for when the decoder hurries, for the tests that set the player's own beside them
 * (src/dj/mdj_decprio.h; fillorder_test, farjump_test). Nothing here is on the unit.
 *
 * Under both the decoder hurries where the player's rule lets it, and besides
 *   A   while less than 4 s are decoded ahead of the playhead (once urgent, until 4.5 s are), or less than 7 s behind
 * it B   the same ahead; behind it less than 2 s, and 7 s while the playhead moves backwards What is missing behind
 * counts where more of the track lies there and the window has room, or the playhead moves backwards. The unit ran A in
 * test player 6f, and could be switched to B, until rule U came with 6f2 (DECISIONS Q203, Q217) */
#ifndef OLD_RULES_H
#define OLD_RULES_H

enum { TODAYS_RULE = 0, OLD_RULE_A, OLD_RULE_B };

/* 1 while the decoder of the window w hurries under one of them; was: the last answer */
static inline int old_dec_urgent(int rule, int seek_req, const mdj_pcm_t *w, int was) {
  const uint32_t want = w->want, base = w->base, top = base + w->len;
  if (seek_req || want < base || (want >= top && top < w->total))
    return 1;
  if (want >= top)
    return 0;
  if (top < w->total && top - want < (was ? w->ahead_hi : w->ahead_lo))
    return 1;
  const uint32_t least = rule == OLD_RULE_A || w->rev ? w->behind_lo : w->near;
  const int more = base > (want > w->keep_behind ? want - w->keep_behind : 0);
  return more && want - base < least && (w->len + MDJ_PCM_BACKCHUNK * 1152 <= w->cap || w->rev);
}
#endif
