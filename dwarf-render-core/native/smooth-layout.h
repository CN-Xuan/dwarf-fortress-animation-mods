/* Supported Windows x64 builds of DFHack smooth-movement. Each record
 * describes ONE installed image. Never infer a build from the version text
 * or apply a global displacement to unrelated functions or SDL slots. */
typedef struct {
    const char *release, *sha256;
    uint32_t collect, stage, proxy, draw_all, movement, redraw;
    uint32_t render, tick_call, readable_return, ramp_gate, ramp_resume;
    uint32_t shift_ratio, sync, context, readable_fn;
    uint32_t copy, copy_ex, revision, previous_viewport;
    uint8_t proxy_byte, tick_byte, readable_byte, ramp_byte;
} SmoothLayout;

static const SmoothLayout smooth_builds[] = {
    {
        .release="53.17-r1", .sha256="bb277c07f8c61168cfc0ecd8bb031925f016dc1df6f994f54baa24dfabe34f5a",
        .collect=0x186e0, .stage=0x1ace0, .proxy=0x1af60, .draw_all=0x1b0c0, .movement=0x1b960, .redraw=0x1c910,
        .render=0x1ccb0, .tick_call=0x1cd34, .readable_return=0x1cf69, .ramp_gate=0x1cfc4, .ramp_resume=0x1d026,
        .shift_ratio=0x1dc60, .sync=0x1e3f0, .context=0x1fc80, .readable_fn=0x1ff60,
        .copy=0x57560, .copy_ex=0x57568, .revision=0x57588, .previous_viewport=0x57590,
        .proxy_byte=0x90, .tick_byte=0x3e, .readable_byte=0xf7, .ramp_byte=0xbc,
    },{
        .release="53.17-r2", .sha256="3ff48a9d88e01cb79438de51083363f2bd4db2d3976789ae28f0b9e74406a245",
        .collect=0x186c0, .stage=0x1acc0, .proxy=0x1af40, .draw_all=0x1b0a0, .movement=0x1b940, .redraw=0x1c8f0,
        .render=0x1cc90, .tick_call=0x1cd14, .readable_return=0x1cf49, .ramp_gate=0x1cfa4, .ramp_resume=0x1d006,
        .shift_ratio=0x1dc40, .sync=0x1e3d0, .context=0x1fc50, .readable_fn=0x1ff30,
        .copy=0x574b8, .copy_ex=0x57558, .revision=0x57578, .previous_viewport=0x57580,
        .proxy_byte=0xb0, .tick_byte=0x5e, .readable_byte=0xe7, .ramp_byte=0xdc,
    },{
        .release="53.18-r1", .sha256="6daefc48000376b5822af9877f870ad084ea39c711e1ba9aaa24209b782bb811",
        .collect=0x186c0, .stage=0x1acc0, .proxy=0x1af40, .draw_all=0x1b0a0, .movement=0x1b940, .redraw=0x1c8f0,
        .render=0x1cc90, .tick_call=0x1cd14, .readable_return=0x1cf49, .ramp_gate=0x1cfa4, .ramp_resume=0x1d006,
        .shift_ratio=0x1dc40, .sync=0x1e3d0, .context=0x1fc50, .readable_fn=0x1ff30,
        .copy=0x57550, .copy_ex=0x57558, .revision=0x57578, .previous_viewport=0x57580,
        .proxy_byte=0xb0, .tick_byte=0x5e, .readable_byte=0xe7, .ramp_byte=0xdc,
    }
};
static const SmoothLayout *active_layout;

static const SmoothLayout *layout_for_digest(const uint8_t digest[32]) {
    const char hex[]="0123456789abcdef";
    char text[65];
    for (int i=0;i<32;i++) {
        text[i*2]=hex[digest[i]>>4];
        text[i*2+1]=hex[digest[i]&15];
    }
    text[64]=0;
    for (size_t i=0;i<sizeof(smooth_builds)/sizeof(smooth_builds[0]);i++)
        if (!strcmp(text,smooth_builds[i].sha256)) return &smooth_builds[i];
    return NULL;
}
