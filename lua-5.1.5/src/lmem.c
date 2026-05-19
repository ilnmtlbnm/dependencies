/*
** $Id: lmem.c,v 1.70.1.1 2007/12/27 13:02:25 roberto Exp $
** Interface to Memory Manager
** See Copyright Notice in lua.h
*/


#include <stddef.h>

#define lmem_c
#define LUA_CORE

#include "lua.h"

#include "ldebug.h"
#include "ldo.h"
#include "lmem.h"
#include "lobject.h"
#include "lstate.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#endif



/*
** About the realloc function:
** void * frealloc (void *ud, void *ptr, size_t osize, size_t nsize);
** (`osize' is the old size, `nsize' is the new size)
**
** Lua ensures that (ptr == NULL) iff (osize == 0).
**
** * frealloc(ud, NULL, 0, x) creates a new block of size `x'
**
** * frealloc(ud, p, x, 0) frees the block `p'
** (in this specific case, frealloc must return NULL).
** particularly, frealloc(ud, NULL, 0, 0) does nothing
** (which is equivalent to free(NULL) in ANSI C)
**
** frealloc returns NULL if it cannot create or reallocate the area
** (any reallocation to an equal or smaller size cannot fail!)
*/



#define MINSIZEARRAY	4


void *luaM_growaux_ (lua_State *L, void *block, int *size, size_t size_elems,
                     int limit, const char *errormsg) {
  void *newblock;
  int newsize;
  if (*size >= limit/2) {  /* cannot double it? */
    if (*size >= limit)  /* cannot grow even a little? */
      luaG_runerror(L, errormsg);
    newsize = limit;  /* still have at least one free place */
  }
  else {
    newsize = (*size)*2;
    if (newsize < MINSIZEARRAY)
      newsize = MINSIZEARRAY;  /* minimum size */
  }
  newblock = luaM_reallocv(L, block, *size, newsize, size_elems);
  *size = newsize;  /* update only when everything else is OK */
  return newblock;
}


void *luaM_toobig (lua_State *L) {
  luaG_runerror(L, "memory allocation error: block too big");
  return NULL;  /* to avoid warnings */
}



/*
** generic allocation routine.
*/
/* dusty-bytes: save the original frealloc pointer on first use to guard
 * against heap corruption overwriting g->frealloc at runtime.  If g->frealloc
 * has been clobbered, fall back to the saved pointer.  This prevents the
 * "function signature mismatch" WASM trap that occurs when the game's audio
 * threading corrupts Lua's global state during long sessions.           */
static lua_Alloc s_saved_frealloc = NULL;
static void *s_saved_ud = NULL;

void *luaM_realloc_ (lua_State *L, void *block, size_t osize, size_t nsize) {
  global_State *g = G(L);
  lua_Alloc f;
  void *ud;
  lua_assert((osize == 0) == (block == NULL));
  /* Save the allocator on first use; use saved copy if g->frealloc is clobbered. */
  if (s_saved_frealloc == NULL) {
    s_saved_frealloc = g->frealloc;
    s_saved_ud = g->ud;
  }
  f  = (g->frealloc == s_saved_frealloc) ? g->frealloc : s_saved_frealloc;
  ud = (g->frealloc == s_saved_frealloc) ? g->ud : s_saved_ud;
  block = (*f)(ud, block, osize, nsize);
  if (block == NULL && nsize > 0) {
#ifdef __EMSCRIPTEN__
    /* dusty-bytes: log OOM before the longjmp so the console shows the
     * allocation size.  MAIN_THREAD_EM_ASM is safe here because the Lua
     * state runs on the game pthread (not the main thread); the macro
     * proxies the call to the main thread synchronously.              */
    MAIN_THREAD_EM_ASM({
      console.warn('[lua-alloc:warn] OOM nsize=' + $0
                   + ' osize=' + $1
                   + ' totalbytes=' + $2);
    }, (int)nsize, (int)osize, (int)g->totalbytes);
#endif
    luaD_throw(L, LUA_ERRMEM);
  }
  lua_assert((nsize == 0) == (block == NULL));
  g->totalbytes = (g->totalbytes - osize) + nsize;
  return block;
}

