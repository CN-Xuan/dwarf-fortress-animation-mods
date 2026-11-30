/* Read every live source byte. Skip only writes into an already initialized
 * owned buffer whose bytes compare equal. This never reuses a live pointer or
 * weakens capture/lifetime checks. */
static volatile LONG64 cache_source_bytes,cache_written_bytes;
#include <emmintrin.h>
static int frame_block_equal(const uint8_t *a,const uint8_t *b,size_t bytes){
    size_t i=0;
    for(;i+64<=bytes;i+=64){
        __m128i diff=_mm_setzero_si128();
        for(int j=0;j<4;++j)diff=_mm_or_si128(diff,_mm_xor_si128(_mm_loadu_si128((const __m128i *)(a+i+j*16)),_mm_loadu_si128((const __m128i *)(b+i+j*16))));
        if(_mm_movemask_epi8(_mm_cmpeq_epi8(diff,_mm_setzero_si128()))!=65535)return 0;
    }
    return !memcmp(a+i,b+i,bytes-i);
}
static void copy_frame_array(void *destination,const void *source,size_t bytes,int initialized){
    size_t written=0;
    for(size_t at=0;at<bytes;){size_t part=bytes-at;if(part>4096)part=4096;
        if(!initialized || !frame_block_equal((uint8_t *)destination+at,(const uint8_t *)source+at,part)){
            memcpy((uint8_t *)destination+at,(const uint8_t *)source+at,part);written+=part;
        }at+=part;
    }
    InterlockedAdd64(&cache_source_bytes,(LONG64)bytes);
    InterlockedAdd64(&cache_written_bytes,(LONG64)written);
}
