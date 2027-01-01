/* mdj_library.h — the rekordbox library of a stick: PIONEER/rekordbox/export.pdb read into tracks, names, covers and
 * playlists, sorted, and browsed.
 *
 * export.pdb (DeviceSQL) is read a page of 4 KB at a time while it is parsed, for a row and its strings lie within
 * their page. So a library of any size costs one page of RAM beside what is made of it. (Mapped whole, a file of 20 MB
 * would take 20 of the unit's 64 MB: the player calls mlockall, which reads a mapping in and locks it.) What stays in
 * memory are the arrays of tracks, names and playlists. They grow by doubling while the file is read, up to the limits
 * in mdj_library_read.h, and are cut to the rows found at the end: 0.4 MB for some hundred tracks.
 *
 * The main loop reads and sorts the library of the player's own stick when that is mounted; the LINK job does it for
 * the other player's (app_link.h). The browser is the main loop's. An independent reader of the same file,
 * tests/pdb_read.py, is what the gate holds this one against. FINDINGS Addendum 55 */
#ifndef MDJ_LIBRARY_H
#define MDJ_LIBRARY_H
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <ctype.h>
#include <limits.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include "../common/mdj_fb.h"
#include "mdj_art.h"
#include "../common/mdj_parts.h"

/* in two pieces; the second uses the first */
#include "mdj_library_read.h"   /* export.pdb read, and sorted */
#include "mdj_library_browse.h" /* the browser */

#endif
