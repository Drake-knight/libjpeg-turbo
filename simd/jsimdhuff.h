/*
 * Copyright 2009 Pierre Ossman <ossman@cendio.se> for Cendio AB
 * Copyright (C) 2011, 2014, 2022, 2025, D. R. Commander.
 * Copyright (C) 2015-2016, 2018, 2022, Matthieu Darbois.
 * Copyright (C) 2020, Arm Limited.
 * Copyright (C) 2026, Vishal Jakhar.
 *
 * This software is provided 'as-is', without any express or implied
 * warranty.  In no event will the authors be held liable for any damages
 * arising from the use of this software.
 *
 * Permission is granted to anyone to use this software for any purpose,
 * including commercial applications, and to alter it and redistribute it
 * freely, subject to the following restrictions:
 *
 * 1. The origin of this software must not be misrepresented; you must not
 *    claim that you wrote the original software. If you use this software
 *    in a product, an acknowledgment in the product documentation would be
 *    appreciated but is not required.
 * 2. Altered source versions must be plainly marked as such, and must not be
 *    misrepresented as being the original software.
 * 3. This notice may not be removed or altered from any source distribution.
 *
 * The Huffman encoders are precision-independent, so unlike the dispatchers
 * declared in jsimd.h and jsimddct.h, these dispatchers are compiled only
 * once.
 */

#include "../src/jchuff.h"
#include "jsimdconst.h"


/* Huffman Encoding */
EXTERN(unsigned int) jsimd_set_huff_encode_one_block(j_compress_ptr cinfo);


/* Progressive Huffman Encoding */
EXTERN(unsigned int) jsimd_set_encode_mcu_AC_first_prepare
  (j_compress_ptr cinfo,
   void (**method) (const JCOEF *, const int *, int, int, UJCOEF *, size_t *));

EXTERN(unsigned int) jsimd_set_encode_mcu_AC_refine_prepare
  (j_compress_ptr cinfo,
   int (**method) (const JCOEF *, const int *, int, int, UJCOEF *, size_t *));
