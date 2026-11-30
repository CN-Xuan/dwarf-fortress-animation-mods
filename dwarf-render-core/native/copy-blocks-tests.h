static int copy_blocks_tests(void){
    int checks=0,failures=0;
#define COPY_CHECK(c) do{++checks;if(!(c)){++failures;printf("copy blocks line %d failed\n",__LINE__);}}while(0)
    uint8_t src[12301],dst[12301];memset(src,0x55,sizeof(src));memset(dst,0,sizeof(dst));
    LONG64 a=cache_source_bytes,b=cache_written_bytes;
    copy_frame_array(dst,src,sizeof(src),0);
    COPY_CHECK(!memcmp(src,dst,sizeof(src)) && cache_written_bytes-b==sizeof(src));
    b=cache_written_bytes;copy_frame_array(dst,src,sizeof(src),1);
    COPY_CHECK(cache_written_bytes==b);
    src[4096]=1;src[12300]=7;copy_frame_array(dst,src,sizeof(src),1);
    COPY_CHECK(!memcmp(src,dst,sizeof(src)));
    COPY_CHECK(cache_written_bytes-b==4096+13);
    COPY_CHECK(cache_source_bytes-a==3*sizeof(src));
    copy_frame_array(dst,src,0,1);COPY_CHECK(cache_source_bytes-a==3*sizeof(src));
    uint8_t left[320],right[320];
    for(int offset=0;offset<16;++offset)for(size_t length=0;length<=300;++length){
        for(size_t i=0;i<sizeof(left);++i)left[i]=right[i]=(uint8_t)(i*37+length);
        COPY_CHECK(frame_block_equal(left+offset,right+offset,length));
        if(length){right[offset+length/2]^=1;COPY_CHECK(!frame_block_equal(left+offset,right+offset,length));}
    }
    printf("differential cache copy: %d checks; failures=%d\n",checks,failures);return failures;
#undef COPY_CHECK
}
