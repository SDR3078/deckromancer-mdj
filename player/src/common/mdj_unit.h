/* mdj_unit.h — which unit this is: the types that the driver knows, the name on the front, and what goes by the type.
 *
 * The driver reads the type from a strap register, and ioctl(/dev/keyb, 0x4004FA00) returns it (mdj_jog_query_unit in
 * mdj_jogring.h). The quoted names are the driver's own. The names behind them follow from what the stock app does for
 * each type: bit 2 = no CD drive, bit 3 = an LED ring in place of the HT1621 glass, bit 4 = the small platters.
 *   0x01  "MDJ_1000_VFD" = MDJ-1000 (CD)
 *   0x05  "MDJ_750_VFD"  = MDJ-900
 *   0x09  "MDJ_1000_LED" = MDJ-1000 (CD)
 *   0x0d  "MDJ_750_LED"  = MDJ-900
 *   0x11  "MDJ_500"      = MDJ-600 (CD)
 *   0x15  "MDJ_250"      = MDJ-500 */
#ifndef MDJ_UNIT_H
#define MDJ_UNIT_H

enum {
  MDJ_UNIT_1000_VFD = 0x01,
  MDJ_UNIT_750_VFD = 0x05,
  MDJ_UNIT_1000_LED = 0x09,
  MDJ_UNIT_750_LED = 0x0d,
  MDJ_UNIT_500 = 0x11,
  MDJ_UNIT_250 = 0x15
};

/* an MDJ-900. What was measured on one is of type 0x0d; 0x05 is assumed to have the same panel */
static inline int mdj_unit_is_900(int unit_type) {
  return unit_type == MDJ_UNIT_750_VFD || unit_type == MDJ_UNIT_750_LED;
}

/* a unit with the big platter: an MDJ-1000 or an MDJ-900. (Not one of a type that nobody knows) */
static inline int mdj_unit_is_big(int unit_type) {
  return unit_type == MDJ_UNIT_1000_VFD || unit_type == MDJ_UNIT_750_VFD || unit_type == MDJ_UNIT_1000_LED ||
         unit_type == MDJ_UNIT_750_LED;
}

/* every MDJ has four hot cue buttons, HOT CUE 1 to 4: the MDJ-500 and MDJ-600 by Gemini's specification, the MDJ-900
 * and the MDJ-1000 by their panels. A unit of an unknown type is taken for the same. Cues E to H are reached through
 * the player's second bank (a bare SHIFT tap goes from A-D to E-H and back: app_input.h). FINDINGS Addendum 51 */
static inline int mdj_unit_pads(int unit_type) {
  (void)unit_type;
  return 4;
}

static inline const char *mdj_unit_name(int unit_type) { /* "the driver's name=the name on the unit" */
  switch (unit_type) {
  case MDJ_UNIT_1000_VFD:
    return "MDJ_1000_VFD=MDJ-1000";
  case MDJ_UNIT_750_VFD:
    return "MDJ_750_VFD=MDJ-900";
  case MDJ_UNIT_1000_LED:
    return "MDJ_1000_LED=MDJ-1000";
  case MDJ_UNIT_750_LED:
    return "MDJ_750_LED=MDJ-900";
  case MDJ_UNIT_500:
    return "MDJ_500=MDJ-600";
  case MDJ_UNIT_250:
    return "MDJ_250=MDJ-500";
  default:
    return "unknown";
  }
}
#endif
