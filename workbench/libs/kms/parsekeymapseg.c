/*
    Copyright (C) 2020-2026, The AROS Development Team. All rights reserved.

    Desc:
        Convert 68K hunk-format keymap seglists to native format.

        This module implements the conversion required for GitHub issue #74:
        "convert the hunk seglist data to 64bit-LE values"

        When loading 68K hunk-format keymaps on 64-bit little-endian systems,
        this code:
        1. Reads 32-bit big-endian pointers from the hunk seglist
        2. Byte-swaps on little-endian systems
        3. Zero-extends to 64-bit IPTR (not sign-extends)
        4. Allocates native-sized structures with proper alignment
        5. Copies and converts all keymap data

        The pointer fields are decoded as unsigned 32-bit values and then
        widened to IPTR before converting to native pointers.
*/

#include <proto/exec.h>

#include <aros/debug.h>
#include <aros/macros.h>

#include <limits.h>
#include <string.h>

#include "kms_intern.h"

#if !AROS_BIG_ENDIAN || (__WORDSIZE != 32)

#define SKIPPTR(ptr) ((ptr) += sizeof(ULONG))

#define CONVBYTE(ptr, destbyte) \
    do { (destbyte) = *(ptr); (ptr)++; } while (0)

#define COPYPTR(ptr, destptr) \
    do { (destptr) = (APTR)(IPTR)AROS_READ_BE_LONG(ptr); SKIPPTR(ptr); } while (0)


UWORD countstrdescr(UBYTE *descr, UBYTE cnt)
{
   IPTR end = (IPTR)descr, tmp;
   UWORD i, entries;

   D(bug("[KMS] %s: count = %d\n", __func__, cnt);)
   entries = cnt << 1;
   D(bug("[KMS] %s:       = %d entries\n", __func__, entries);)

   for (i = 0; i < entries; i++)
   {
      tmp = (IPTR)descr + descr[(i * 2)] + descr[(i * 2) + 1];
      if (tmp > end)
         end = tmp;
   }
   D(bug("[KMS] %s: %d bytes\n", __func__, (end - (IPTR)descr) + 1);)
   return (end - (IPTR)descr) + 1;
}

UWORD countdkdescr(UBYTE *descr, UBYTE cnt)
{
   IPTR end = (IPTR)descr, tmp;
   UWORD i, entries;

   D(bug("[KMS] %s: count = %d\n", __func__, cnt);)
   entries = 1 << cnt;
   D(bug("[KMS] %s:       = %d entries\n", __func__, entries);)

   for (i = 0; i < entries; i++)
   {
      switch (descr[(i * 2)])
      {
         case 0:
         case DPF_DEAD:
            {
               tmp = (IPTR)&descr[(i * 2) + 1];
               if (tmp > end)
                  end = tmp;
            }
            break;
         case DPF_MOD:
            {
               tmp = (IPTR)descr + descr[(i * 2) + 1] + 18;
               if (tmp > end)
                  end = tmp;
            }
            break;
      }
   }
   D(bug("[KMS] %s: %d bytes\n", __func__, (end - (IPTR)descr) + 1);)
   return (end - (IPTR)descr) + 1;
}

BPTR parsekeymapseg(BPTR km_seg)
{
   struct KeyMapNode tmp_nativekm = { 0 }, *kmnative = NULL;
   BPTR kmnative_seg = BNULL;

   D(bug("[KMS] %s(0x%p)\n", __func__, km_seg);)
   if (km_seg && (IPTR)BADDR(km_seg) < UINT_MAX)
   {
      ULONG kmsegsize = sizeof(BPTR) + sizeof(struct KeyMapNode);
      APTR alloctmp;
      UBYTE *ptr, *tmpptr, keyval;
      int i, size;

      /* Clear temporary keymap struct */
      memset(&tmp_nativekm, 0, sizeof (struct KeyMapNode));

      /* Get start of keymap. */ 
      ptr = (UBYTE *)(BADDR(km_seg)) + sizeof(BPTR);

      SKIPPTR(ptr);	    	    	        /* kn_Node.ln_Succ	*/
      SKIPPTR(ptr);	    	    	        /* kn_Node.ln_Pred	*/
      CONVBYTE(ptr, tmp_nativekm.kn_Node.ln_Type);  /* kn_Node.ln_Type	*/	
      CONVBYTE(ptr, tmp_nativekm.kn_Node.ln_Pri);   /* kn_Node.ln_Pri	*/
      COPYPTR(ptr, tmp_nativekm.kn_Node.ln_Name);   /* kn_Node.ln_Name	*/
      D(bug("[KMS] %s: keymap name @ 0x%p = '%s'\n", __func__, tmp_nativekm.kn_Node.ln_Name, tmp_nativekm.kn_Node.ln_Name);)
      size_t name_size = strlen(tmp_nativekm.kn_Node.ln_Name) + 1;
      kmsegsize += AROS_ROUNDUP2(name_size, 2);

      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_LoKeyMapTypes);
      D(bug("[KMS] %s: km_LoKeyMapTypes @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_LoKeyMapTypes);)
      kmsegsize += 0x40;
         COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_LoKeyMap);
         D(bug("[KMS] %s: km_LoKeyMap @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_LoKeyMap);)
         kmsegsize += (0x40 * sizeof(IPTR));
         for (i = 0; i < 0x40; i++)
         {
            tmpptr = (UBYTE *)tmp_nativekm.kn_KeyMap.km_LoKeyMapTypes;
            keyval = tmpptr[i];
            D(bug("[KMS] %s: lktype #%02u = %02x \n", __func__, i, keyval);)
            if (keyval & (KCF_STRING|KCF_DEAD))
            {
               const UBYTE *tmpkeym = (const UBYTE *)tmp_nativekm.kn_KeyMap.km_LoKeyMap;
               APTR keym = (APTR)(IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
               D(bug("[KMS] %s: %02u: lk descr @ %p\n", __func__, i, keym);)
               tmpptr = (UBYTE *)keym;
               if (keyval & KCF_STRING)
               {
                  size = countstrdescr(tmpptr, __builtin_popcount(keyval));
                  kmsegsize += AROS_ROUNDUP2(size, 2);
               }
               else
               {
                  size = countdkdescr(tmpptr, __builtin_popcount(keyval));
                  kmsegsize += AROS_ROUNDUP2(size, 2);
               }
            }
         }
      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_LoCapsable);
      D(bug("[KMS] %s: km_LoCapsable @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_LoCapsable);)
      kmsegsize += 8;
      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_LoRepeatable);
      D(bug("[KMS] %s: km_LoRepeatable @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_LoRepeatable);)
      kmsegsize += 8;
      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_HiKeyMapTypes);
      D(bug("[KMS] %s: km_HiKeyMapTypes @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_HiKeyMapTypes);)
      kmsegsize += 0x40;
         COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_HiKeyMap);
         D(bug("[KMS] %s: km_HiKeyMap @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_HiKeyMap);)
         kmsegsize += (0x40 * sizeof(IPTR));
         for (i = 0; i < 0x38; i++)
         {
            tmpptr = (UBYTE *)tmp_nativekm.kn_KeyMap.km_HiKeyMapTypes;
            keyval = tmpptr[i];
            D(bug("[KMS] %s: hktype #%02u = %02x \n", __func__, i, keyval);)
            if (keyval & (KCF_STRING|KCF_DEAD))
            {
               const UBYTE *tmpkeym = (const UBYTE *)tmp_nativekm.kn_KeyMap.km_HiKeyMap;
               APTR keym = (APTR)(IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
               D(bug("[KMS] %s: %02u: hk descr @ %p\n", __func__, i, keym);)
               tmpptr = (UBYTE *)keym;
               if (keyval & KCF_STRING)
                  kmsegsize += AROS_ROUNDUP2(countstrdescr(tmpptr, __builtin_popcount(keyval)), 2);
               else
                  kmsegsize += AROS_ROUNDUP2(countdkdescr(tmpptr, __builtin_popcount(keyval)), 2);
            }
         }
      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_HiCapsable);
      D(bug("[KMS] %s: km_HiCapsable @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_HiCapsable);)
      kmsegsize += 8;
      COPYPTR(ptr, tmp_nativekm.kn_KeyMap.km_HiRepeatable);
      D(bug("[KMS] %s: km_HiRepeatable @ 0x%p\n", __func__, tmp_nativekm.kn_KeyMap.km_HiRepeatable);)
      kmsegsize += 8;

      /* allocate our new segment/structure and populate it .. */
      if ((alloctmp = AllocMem(kmsegsize, MEMF_CLEAR)) != NULL)
      {
         kmnative = (struct KeyMapNode *)((IPTR)alloctmp + sizeof(BPTR));
         D(bug("[KMS] %s: allocated %d bytes @ 0x%p for native KeyMapNode\n", __func__, kmsegsize, kmnative);)
         ptr = (UBYTE *)&kmnative[1];
         D(bug("[KMS] %s: data starts @ 0x%p\n", __func__, ptr);)
         kmnative->kn_Node.ln_Pri = tmp_nativekm.kn_Node.ln_Pri;
         kmnative->kn_Node.ln_Type = tmp_nativekm.kn_Node.ln_Type;
         kmnative->kn_Node.ln_Name = (char *)((IPTR)alloctmp + kmsegsize - name_size);
         if ((IPTR)kmnative->kn_Node.ln_Name & 0x1)
            kmnative->kn_Node.ln_Name -= 1;
         strlcpy(kmnative->kn_Node.ln_Name, tmp_nativekm.kn_Node.ln_Name, name_size);
         kmnative->kn_KeyMap.km_LoKeyMapTypes = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_LoKeyMapTypes, (APTR)kmnative->kn_KeyMap.km_LoKeyMapTypes, 0x40);
         ptr += 0x40;
         kmnative->kn_KeyMap.km_LoKeyMap = (IPTR *)ptr;
         //CopyMem(tmp_nativekm.kn_KeyMap.km_LoKeyMap, (APTR)kmnative->kn_KeyMap.km_LoKeyMap, 0x40 * sizeof(IPTR));
         ptr += (0x40 * sizeof(IPTR));
         kmnative->kn_KeyMap.km_LoCapsable = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_LoCapsable, (APTR)kmnative->kn_KeyMap.km_LoCapsable, 8);
         ptr += 8;
         kmnative->kn_KeyMap.km_LoRepeatable = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_LoRepeatable, (APTR)kmnative->kn_KeyMap.km_LoRepeatable, 8);
         ptr += 8;
         kmnative->kn_KeyMap.km_HiKeyMapTypes = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_HiKeyMapTypes, (APTR)kmnative->kn_KeyMap.km_HiKeyMapTypes, 0x38);
         ptr += 0x40;
         kmnative->kn_KeyMap.km_HiKeyMap = (IPTR *)ptr;
         //CopyMem(tmp_nativekm.kn_KeyMap.km_HiKeyMap, (APTR)kmnative->kn_KeyMap.km_HiKeyMap, 0x38 * sizeof(IPTR));
         ptr += (0x40 * sizeof(IPTR));
         kmnative->kn_KeyMap.km_HiCapsable = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_HiCapsable, (APTR)kmnative->kn_KeyMap.km_HiCapsable, 7);
         ptr += 8;
         kmnative->kn_KeyMap.km_HiRepeatable = ptr;
         CopyMem(tmp_nativekm.kn_KeyMap.km_HiRepeatable, (APTR)kmnative->kn_KeyMap.km_HiRepeatable, 7);
         ptr += 8;

         /* finally handle the "strings" in km_LoKeyMap & km_HiKeyMap */
         for (i = 0; i < 0x40; i ++)
         {
            const UBYTE *tmpkeym = (const UBYTE *)tmp_nativekm.kn_KeyMap.km_LoKeyMap;
            if (kmnative->kn_KeyMap.km_LoKeyMapTypes[i] & (KCF_STRING|KCF_DEAD))
            {
               APTR keym = (APTR)(IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
               D(bug("[KMS] %s: lk %02u: %p\n", __func__, i, keym);)
               UWORD descrsize;
               tmpptr = (UBYTE *)keym;
               if (kmnative->kn_KeyMap.km_LoKeyMapTypes[i] & KCF_STRING)
                  descrsize = countstrdescr(tmpptr, __builtin_popcount(kmnative->kn_KeyMap.km_LoKeyMapTypes[i]));
               else
                  descrsize = countdkdescr(tmpptr, __builtin_popcount(kmnative->kn_KeyMap.km_LoKeyMapTypes[i]));
               CopyMem((APTR)tmpptr, ptr, descrsize);
               ((IPTR *)kmnative->kn_KeyMap.km_LoKeyMap)[i] = (IPTR)ptr;
               ptr += AROS_ROUNDUP2(descrsize, 2);
               D(bug("[KMS] %s:        -> %p (%d bytes)\n", __func__, kmnative->kn_KeyMap.km_LoKeyMap[i], descrsize);)
            }
            else
            {
               IPTR *tmplk = (IPTR *)&kmnative->kn_KeyMap.km_LoKeyMap[i];
               *tmplk = (IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
            }
         }
         for (i = 0; i < 0x38; i ++)
         {
            const UBYTE *tmpkeym = (const UBYTE *)tmp_nativekm.kn_KeyMap.km_HiKeyMap;
            if (kmnative->kn_KeyMap.km_HiKeyMapTypes[i] & (KCF_STRING|KCF_DEAD))
            {
               APTR keym = (APTR)(IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
               D(bug("[KMS] %s: hk %02u: %p\n", __func__, i, keym);)
               UWORD descrsize;
               tmpptr = (UBYTE *)keym;
               if (kmnative->kn_KeyMap.km_HiKeyMapTypes[i] & KCF_STRING)
                  descrsize = countstrdescr(tmpptr, __builtin_popcount(kmnative->kn_KeyMap.km_HiKeyMapTypes[i]));
               else
                  descrsize = countdkdescr(tmpptr, __builtin_popcount(kmnative->kn_KeyMap.km_HiKeyMapTypes[i]));
               CopyMem((APTR)tmpptr, ptr, descrsize);
               ((IPTR *)kmnative->kn_KeyMap.km_HiKeyMap)[i] = (IPTR)ptr;
               ptr += AROS_ROUNDUP2(descrsize, 2);
               D(bug("[KMS] %s:        -> %p (%d bytes)\n", __func__, kmnative->kn_KeyMap.km_HiKeyMap[i], descrsize);)
            }
            else
            {
               IPTR *tmplk = (IPTR *)&kmnative->kn_KeyMap.km_HiKeyMap[i];
               *tmplk = (IPTR)AROS_READ_BE_LONG(tmpkeym + i * sizeof(ULONG));
            }
         }
      }
      kmnative_seg = (BPTR)alloctmp;
   }
   return  kmnative_seg;
};
#endif
