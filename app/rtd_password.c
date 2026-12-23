/* Wi-Fi password entry: every printable ASCII character on one grid, picked with the knobs. */
enum { PW_COLUMNS=13, PW_ROWS=8, PW_CHARS=95, PW_REPEAT_DELAY=450, PW_REPEAT=90 };
static char pw_ssid[33], pw_buf[64];
static uint8_t pw_len, pw_cursor;
static uint8_t pw_other;                          /* a hidden network: 1 its name first, 2 then its password */
static uint32_t pw_repeat_at;

static char pw_char(int i)
{
    if(i<26) return (char)('a'+i);
    if(i<52) return (char)('A'+i-26);
    return "1234567890.-_!@#$%&*+=/?:,()[]{}<>;'\"`~^|\\ "[i-52];
}

/* A password that failed to join is kept for correction. One that joined is never shown again. */
static RTD_UI void pw_open(const char *ssid)
{
    if(!ssid[0] || !w_eq(pw_ssid,ssid) || plat_wifi_kept(ssid)) {
        pw_buf[0]=0;
        pw_len=0;
    }
    w_cpy(pw_ssid,ssid,sizeof pw_ssid);
    pw_other=!ssid[0];
    pw_cursor=0;
    pw_repeat_at=plat_ms()+PW_REPEAT_DELAY;
    plat_enc(EN_K1);                              /* turns made on the previous pages */
    plat_enc(EN_K2);
    ui_page_set(PG_PASS);
}

static RTD_UI void pw_input(uint32_t now,uint32_t down,int32_t turn)
{
    int next=(pw_cursor+plat_enc(EN_K1)+turn)%PW_CHARS;
    if(next<0) next+=PW_CHARS;
    next+=plat_enc(EN_K2)*PW_COLUMNS;             /* rows stop at the ends and keep the column */
    while(next<0) next+=PW_COLUMNS;
    while(next>=PW_CHARS) next-=PW_COLUMNS;
    pw_cursor=(uint8_t)next;

    if((down&RB(SEL)) && pw_len<(pw_other==1?sizeof pw_ssid:sizeof pw_buf)-1u) {
        pw_buf[pw_len++]=pw_char(next);
        pw_buf[pw_len]=0;
        ui_msg[0]=0;
    }
    if((down&RB(OCTDN)) || ((now&RB(OCTDN)) && (int32_t)(plat_ms()-pw_repeat_at)>=0)) {
        pw_repeat_at=plat_ms()+((down&RB(OCTDN))?PW_REPEAT_DELAY:PW_REPEAT);
        if(pw_len) pw_buf[--pw_len]=0;
        ui_msg[0]=0;
    }
    if(down&RB(HOME)) {
        ui_page_set(PG_NETS);
    } else if(down&RB(PLAY)) {
        if(pw_other==1) {
            if(pw_len) {
                w_cpy(pw_ssid,pw_buf,sizeof pw_ssid);
                pw_buf[0]=0;
                pw_len=0;
                pw_other=2;
            }
        } else if(pw_len<8 && !(pw_other && !pw_len)) {   /* a hidden network may be open */
            w_cpy(ui_msg,"8 CHARACTERS MINIMUM",sizeof ui_msg);
        } else {
            wifi_join_to(pw_ssid,pw_buf);         /* saved once it joins */
            ui_page_set(PG_WIFI);
        }
    }
}

static RTD_UI int pw_changed(int slot,const char *key)
{
    if(w_eq(ui_key[slot],key)) return 0;
    w_cpy(ui_key[slot],key,UI_KEY);
    return 1;
}

static RTD_UI void ui_pass(void)
{
    char name[33],text[UI_KEY];
    ssid_show(name,pw_other==1?"HIDDEN NETWORK":pw_ssid,22);
    ui_title(0,pw_other==1?"NETWORK NAME":"PASSWORD","");
    snprintf(text,sizeof text,"%u/%u",(unsigned)pw_len,pw_other==1?32u:63u);
    ui_row(1,20,20,name,text,K_DIM,K_DIM,K_BG);
    snprintf(text,sizeof text,"E%s",pw_buf);
    if(pw_changed(2,text)) {
        const char *end=pw_buf;
        while(text_w(&FONT_S,end)>218) end++;
        cv_begin(240,24,K_PANEL);
        cv_text(8,4,&FONT_S,end,K_TEXT);
        cv_rect(9+text_w(&FONT_S,end),4,2,16,K_CORAL);
        cv_blit(0,40);
    }
    for(int row=0;row<PW_ROWS;row++) {
        int selected=pw_cursor/PW_COLUMNS==row?pw_cursor%PW_COLUMNS:-1;
        snprintf(text,sizeof text,"P%d",selected);
        if(!pw_changed(3+row,text)) continue;
        ui_stretch_turn();
        cv_begin(240,17,K_BG);
        for(int column=0;column<PW_COLUMNS && row*PW_COLUMNS+column<PW_CHARS;column++) {
            char one[2]={pw_char(row*PW_COLUMNS+column),0};
            const char *label=one[0]==' '?"SPACE":one;
            int x=3+column*18,width=one[0]==' '?48:18;
            if(column==selected) cv_rect(x,0,width,17,K_CORAL);
            cv_text(x+(width-text_w(&FONT_S,label))/2,0,&FONT_S,label,column==selected?K_BG:K_TEXT);
        }
        cv_blit(0,(uint32_t)(68+row*17));
    }
    ui_row(12,206,18,ui_msg[0]?ui_msg:"K1 CHARACTER",ui_msg[0]?"":"K2 ROW",ui_msg[0]?K_CORAL:K_DIM,K_DIM,K_BG);
    ui_row(13,226,14,pw_other==1?"SEL:ADD|OCT-:DEL|PLAY:NEXT":"SEL:ADD|OCT-:DEL|PLAY:JOIN","HOME:BACK",K_DIM,K_DIM,K_BG);
}
