/* The DIAL page: controls, automatic changes and drawing. */
static RTD_UI void mosaic_dial_next(void)
{
    RadioMemory *m=radio_memory;
    if(mosaic_source==SOURCE_USB) {m->dial.tuned_at=plat_ms();return;}
    uint32_t save=m->home_save_at;
    int step=1+(int)(plat_ticks24()%509u),action=TUNE_SELECT;
    unsigned before=mosaic_focus[mosaic_source];
    if(mosaic_browse_source(mosaic_source)) {
        mosaic_live_focus(mosaic_source,step);
        if(mosaic_focus[mosaic_source]==before) mosaic_live_focus(mosaic_source,1);
    } else if(mosaic_source==SOURCE_APOREE) action=TUNE_RANDOM;
    else if(mosaic_source==SOURCE_FAVORITES) {
        mosaic_fav_focus(step);
        if(mosaic_focus[SOURCE_FAVORITES]==before) mosaic_fav_focus(1);
    } else mosaic_focus[SOURCE_DEMO]=mosaic_wrap(before+1u,3u);
    m->dial.lock=0;
    m->dial.tuned_at=m->dial.jumped_at=plat_ms();
    mosaic_tune(action);
    m->home_save_at=save;                            /* Saved on leaving: each change would wear the flash. */
    ui_dirty=1;
}
static RTD_UI void mosaic_dial_service(void)
{
    if(!radio_memory) return;
    RadioDial *d=&radio_memory->dial;
    d->power=radio_want || radio_demo_on;
    if(ui_page!=PG_DIAL) d->key=0;
    if(!d->on || !d->power || !dial_seconds[d->rate] || d->lock || d->key || radio_recording || mosaic_bank ||
       radio_memory->usb_receiving || radio_memory->live_scan) {
        d->tuned_at=plat_ms();return;
    }
    /* Count the time heard. A station that does not answer leaves after 12 s. */
    uint32_t wait=mosaic_receiving()?dial_seconds[d->rate]*1000u:12000u;
    if(mosaic_receiving() && d->arrive>.9f) d->tuned_at=plat_ms();
    if(plat_ms()-d->tuned_at>=wait) mosaic_dial_next();
}
static RTD_UI void mosaic_dial_controls(const int32_t *k,int turn,int algo,uint32_t down,uint32_t keys,uint32_t on)
{
    RadioDial *d=&radio_memory->dial;
    if(k[0]) {
        d->lock=0;
        int tune=d->tune+k[0]*DIAL_STEP;
        if((tune>100 || tune<-100) && plat_ms()-d->jumped_at>=1500u) {
            /* Past the edge: the next station, from its other side. */
            d->tune=tune>0?-100:100;
            mosaic_dial_next();
        } else d->tune=(int8_t)mosaic_limit(tune,-100,100);
    }
    d->hiss=(uint8_t)mosaic_limit(d->hiss+k[1],0,100);
    d->drift=(uint8_t)mosaic_limit(d->drift+k[2],0,100);
    d->rate=(uint8_t)mosaic_limit(d->rate+k[3],0,DIAL_RATES-1);
    if(on) d->key=(uint8_t)(32-__builtin_clz(on));
    else if(d->key && !(keys>>(d->key-1u)&1u)) d->key=keys?(uint8_t)(32-__builtin_clz(keys)):0;
    if(algo) mosaic_home_source(algo);
    if(turn) mosaic_dial_next();
    if(down&RB(SEL)) d->lock^=1u;
    if(down&RB(PLAY)) mosaic_home_play();
}
