/* SPDX-License-Identifier: MPL-2.0 */
/* The Locustream server's HTTP Date is for display only. Epoch: 2024-01-01. */
static const uint8_t mic_month_days[]={31,28,31,30,31,30,31,31,30,31,30,31};
static uint32_t mic_clock_epoch,mic_clock_ms;

static RTD_MINSIZE __attribute__((noinline)) unsigned mic_days(unsigned year,unsigned month)
{
    unsigned days=year*365u+(year+3u)/4u;
    for(unsigned m=0;m<month;m++)
        days+=mic_month_days[m]+(m==1u && year%4u==0);
    return days;
}
static unsigned mic_number(const char *p)
{
    return (unsigned)(p[0]-'0')*10u+(unsigned)(p[1]-'0');
}
#ifndef PLAT_HOST
RTD_MINSIZE void rtd_clock_date(const char *url,const char *date)
{
    if(!live_is_field_stream(url) ||
       strlen(date)!=29u || memcmp(date+25," GMT",4u)) return;
    static const char months[]="JanFebMarAprMayJunJulAugSepOctNovDec";
    unsigned month=0;
    while(month<12u && memcmp(months+month*3u,date+8,3u)) month++;
    unsigned year=mic_number(date+12)*100u+mic_number(date+14);
    unsigned day=mic_number(date+5),hour=mic_number(date+17);
    unsigned minute=mic_number(date+20),second=mic_number(date+23);
    if(year<2025u || year>2099u || month>=12u || day<1u ||
       day>mic_month_days[month]+(unsigned)(month==1u && year%4u==0) ||
       hour>=24u || minute>=60u || second>=60u) return;
    uint32_t utc=(mic_days(year-2024u,month)+day-1u)*86400u+hour*3600u+minute*60u+second;
    uint32_t key=plat_lock();
    mic_clock_ms=plat_ms();
    mic_clock_epoch=utc;
    plat_unlock(key);
}
#endif
static RTD_MINSIZE __attribute__((noinline)) int mic_clock_text(char *text,unsigned size,unsigned item)
{
    /* Quarter-hour offsets for the catalog. North America and Europe observe DST. */
    static const int8_t zones[]={-20,4,4,0,4,8,0,4,-32,4,36,-20,0,4,0,4,0,4,22,4,4,4};
    _Static_assert(sizeof zones==LIVE_MIC_COUNT,"Locustream clock zones");
    uint32_t key=plat_lock(),utc=mic_clock_epoch,at=mic_clock_ms;
    plat_unlock(key);
    if(!utc || item>=LIVE_MIC_COUNT) return 0;
    utc+=(plat_ms()-at)/1000u;
    unsigned year=(utc/86400u)/366u;
    while(mic_days(year+1u,0)*86400u<=utc) year++;
    int zone=zones[item];
    if(zone!=22 && zone!=36) {
        unsigned march=mic_days(year,2),start,end;
        if(zone<0) {
            unsigned november=mic_days(year,10);
            start=(march+13u-march%7u)*86400u+(unsigned)(2-zone/4)*3600u;
            end=(november+6u-november%7u)*86400u+(unsigned)(1-zone/4)*3600u;
        } else {
            unsigned october=mic_days(year,9);
            start=(march+30u-(march+31u)%7u)*86400u+3600u;
            end=(october+30u-(october+31u)%7u)*86400u+3600u;
        }
        if(utc>=start && utc<end) zone+=4;
    }
    uint32_t local=utc+zone*900;
    unsigned day=local/86400u;
    if(day<mic_days(year,0)) year--;
    if(day>=mic_days(year+1u,0)) year++;
    unsigned month=0;
    while(month<11u && day>=mic_days(year,month+1u)) month++;
    snprintf(text,size,"%02u/%02u/%04u %02u:%02u:%02u",
        day-mic_days(year,month)+1u,month+1u,year+2024u,
        local/3600u%24u,local/60u%60u,local%60u);
    return 1;
}
