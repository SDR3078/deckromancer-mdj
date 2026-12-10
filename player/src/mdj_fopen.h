/* mdj_fopen.h — one place every reader opens its files through (Addendum 53). A path under MDJ_LINK_PREFIX is a file on the
 * OTHER player's stick, served over the LINK port (mdj_link.h); everything else is a plain fopen. The readers (mdj_mp3.h,
 * mdj_src.h, mdj_art.h, the ANLZ slurps) do not know the difference: the link client hands back a FILE* built with
 * fopencookie (musl and glibc both have it), with its own 64 KB read-ahead, so decoding a remote track costs one request
 * per 64 KB and a seek costs one. The hook is installed by the player; tests and tools never set it and get fopen. */
#ifndef MDJ_FOPEN_H
#define MDJ_FOPEN_H
#include <stdio.h>
#include <string.h>
#define MDJ_LINK_PREFIX "/@link/"                 /* "/@link/Contents/x.mp3" = Contents/x.mp3 on the peer's stick */
#define MDJ_LINK_PREFIX_LEN 7
static FILE*(*mdj_fopen_hook)(const char*path,const char*mode)=0;
static inline int mdj_path_is_link(const char*path){ return path&&!strncmp(path,MDJ_LINK_PREFIX,MDJ_LINK_PREFIX_LEN); }
__attribute__((noinline,unused)) static FILE* mdj_fopen(const char*path,const char*mode){
  if(mdj_path_is_link(path)) return mdj_fopen_hook?mdj_fopen_hook(path,mode):NULL;
  return fopen(path,mode);
}
#endif
