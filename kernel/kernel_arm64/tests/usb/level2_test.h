/* Byte streams pass through the same dispatch entry as the console driver. */
static void level2_test(void)
{
    assert(!window_command("/w1 mosaic"));
    assert(!window_command("/w19 title SQ2"));
    for (unsigned i=0; i<WM_COUNT; ++i) {
        struct rect b = windows[i].box;
        assert(shown(i) && b.w >= 25 && b.h == 12);
        for (unsigned y=b.y;y<b.y+b.h;y++)
            for (unsigned x=b.x;x<b.x+b.w;x++) assert(owners[y][x]==i);
    }
    assert(shadow[36][76+4].glyph == '1' && shadow[36][76+5].glyph == '9');
    assert(shadow[36][76+7].glyph == 'S');
    assert(!window_command("/w20 select") && focus==19);
    action(WM_NEXT);
    assert(focus==0);
    action(WM_PREVIOUS);
    action(WM_MAX);
    assert(focus==19 && layout==FULL);
    action(WM_MAX);
    assert(focus==19 && layout==MOSAIC);
    SEND(18, "\033\161\001\033\163\012\033\172");
    hot(22);
    assert(layout==CUSTOM && focus==19 && surfaces[18].front[0]==10);
    for (unsigned i=0; i<WM_COUNT; i++)
        assert(owners[windows[i].box.y][windows[i].box.x+4]==i);
    assert(owners[30][90]==19);
    assert(!window_command("/w19 select") && owners[30][90]==18);
    hot(16);
    assert(layout==MOSAIC && surfaces[18].front[0]==10);
    SEND(18, "\033\161\000");
    hot(10);
    assert(layout==GRID && focus==0 && !shown(4));
    puts("PASS 20-pane coverage, two-digit selection, titles, wrap and maximize");
    unsigned used = pool_end;
    SEND(0, "\033\160\000\033\066\001");
    SEND(1, "\033\040\000\002\002\020\010\007\000");
    assert(windows[1].box.x == 64);
    SEND(0, "\033\066\000");
    SEND(1, "\033\040\000\002\002\020\010\007\000");
    assert(windows[1].box.x == 2);
    SEND(0, "\033\160\000");
    puts("PASS protected pane blocks current-screen overlap until DWProtSw is cleared");
    struct window *w = &windows[0];
    SEND(0, "\033\044");
    assert(w->ended && !shown(0));
    SEND(0, "A");
    check_size(80,24);
    assert(!w->ended && w->text[0][0].glyph == 'A');
    SEND(0, "\033\042\001\000\000\020\010\017\003B");
    SEND(0, "\033\042\001\000\000\010\004\017\004C");
    assert(w->depth == 2 && w->text[0][0].glyph == 'C');
    SEND(0, "\033\043");
    assert(w->depth == 1 && w->text[0][0].glyph == 'B');
    SEND(0, "\033\043");
    assert(w->depth == 0 && w->text[0][0].glyph == 'A' && pool_end == used);
    SEND(0, "\033\042\000\000\000\020\010\017\003D\033\043");
    assert(w->text[0][0].glyph == 'D' && pool_end == used);
    SEND(0, "\033\045\001\001\004\00212345678");
    check_size(4,2);
    assert(w->text[1][1].glyph == '5' && w->text[2][1].glyph == ' ');
    SEND(0, "\033\045\377\377\002\002\014");
    check_size(4,2);
    assert(w->text[0][0].glyph == 'D' && w->text[1][1].glyph == ' ');
    SEND(0, "\033\044\033\041");
    for (unsigned i=0; i<9; i++)
        SEND(0, "\033\042\000\000\000\010\004\017\003");
    assert(w->depth == 8);
    SEND(0, "\033\044\033\041");
    assert(!w->depth && pool_end == used);
    puts("PASS lazy DWEnd, saved and destructive overlays, nesting limit and scoped scrolling");

    SEND(0, "\033\062\012\033\075\001TEST\033\054\106\001\000");
    assert(w->need == 10 && w->used == 3);
    SEND(1, "\014independent");
    SEND(0, "\000\000\000\000\004\000\001");
    assert(lookup(0x4601) && lookup(0x4601)->capacity == 12);
    SEND(1, "\033\055\106\001\000\002\000\003");
    assert(!memcmp(&windows[1].text[3][2],w->text[0],4*sizeof(struct wm_cell)));
    SEND(0, "\033\054\106\001\000\000\000\000\000\005\000\001");
    assert(lookup(0x4601)->width == 4);
    SEND(0, "\033\055\106\001\377\377\377\377\033\052\106\001");
    assert(pool_end == used);
    puts("PASS split GetBlk, interleaved streams, cross-device attributes and bounds");

    SEND(0, "\033\040\010\000\000\050\030\017\000\000");
    struct surface *g = &surfaces[0];
    assert(g->mode == 1 && w->screen == 8);
    SEND(0, "\033\063\003\014\033\074\001\033\077\001 ");
    assert(g->front[0] == 3 && w->text_x == 4);
    SEND(0, "\033\063\006\033\077\000\033\074\000 ");
    assert(g->front[4] == 6 && w->text_x == 12);
    SEND(0, "\033\063\000\014A");
    unsigned colored = 0;
    for (unsigned j=0;j<8;j++)
        for (unsigned i=0;i<8;i++)
            colored += g->front[j*WM_WIDTH+i] == 15;
    assert(colored && colored < 64);
    puts("PASS graphics text, transparent background and proportional spacing");
    SEND(0, "\033\102\002\177\000\277");
    assert(g->front[191*WM_WIDTH+319] == 15);
    SEND(0, "\033\065\000\033\100\000\012\000\024\033\105\000\012\000\000");
    assert(w->pen_x == 10 && w->pen_y == 20 && g->front[20*WM_WIDTH+20] == 15);
    SEND(0, "\033\107\377\366\377\354");
    assert(!w->pen_x && !w->pen_y);
    for (unsigned op=0;op<4;op++) {
        const unsigned expected[]={6,2,7,5};
        char cmd[]={27,47,0,27,50,3,27,66,0,8,0,8,27,47,(char)op,27,50,6,27,66,0,8,0,8};
        send(0,cmd,sizeof cmd);
        assert(g->front[8*WM_WIDTH+8] == expected[op]);
    }
    SEND(0, "\033\057\000\033\100\000\040\000\040\033\110\000\060\000\060");
    SEND(0, "\033\100\000\050\000\050\033\062\011\033\117");
    assert(g->front[40*WM_WIDTH+40] == 9 && g->front[32*WM_WIDTH+32] == 6);
    assert(!g->front[41*WM_WIDTH+31]);
    SEND(0, "\033\062\014");
    static const char arc[]={27,0x52,0,6,0,6,0,1,0,0,0,0,0,1};
    for (unsigned i=0; i<sizeof arc; ++i) send(0,arc+i,1);
    assert(!w->prefix && g->front[40*WM_WIDTH+46] == 12 && g->front[40*WM_WIDTH+34] == 9);
    static uint8_t before[WM_WIDTH * WM_HEIGHT], outer[WM_WIDTH * WM_HEIGHT];
    memcpy(before, g->front, sizeof before);
    SEND(0, "\033\042\001\004\003\014\010\017\003");
    assert(pool_end == used+96*64 && w->depth == 1);
    SEND(0, "\033\062\012\033\117");
    for (unsigned j=0; j<WM_HEIGHT; ++j)
        for (unsigned i=0; i<WM_WIDTH; ++i)
            assert(g->front[j*WM_WIDTH+i] == ((i>=32 && i<128 && j>=24 && j<88) ?
                10 : before[j*WM_WIDTH+i]));
    memcpy(outer, g->front, sizeof outer);
    SEND(0, "\033\042\001\002\001\010\004\017\001");
    assert(w->depth == 2 && g->clip.x == 48 && g->clip.y == 32);
    SEND(0, "\033\042\001\007\003\002\002\017\002");
    assert(w->depth == 2);
    SEND(0, "\033\057\003\033\100\000\000\000\000\033\112\001\077\000\307");
    SEND(0, "scroll\r\nscroll\r\nscroll\r\nscroll\r\nscroll\r\n");
    SEND(0, "\033\043");
    assert(!memcmp(outer,g->front,sizeof outer) && !w->logic);
    SEND(0, "\033\043");
    assert(!memcmp(before,g->front,sizeof before) && pool_end == used && w->pen_x == 40);
    SEND(0, "\033\042\000\001\001\002\002\017\003\033\163\007\033\043");
    assert(g->front[8*WM_WIDTH+8]==7 && pool_end==used);
    SEND(0, "\033\042\001\001\001\002\002\017\003");
    assert(pool_end > used);
    SEND(0, "\033\044X");
    assert(pool_end == used && !g->clip.w);
    puts("PASS graphics overlays, nested restore, XOR, flood and scroll clipping, write-through and release");
    check_size(80,24);
    assert(!g->mode && !w->style && w->fg == 15 && !w->bg && !w->depth);
    puts("PASS graphics scaling, signed coordinates, pen movement, logic, fill, split Arc and reset");
}
