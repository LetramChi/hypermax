# Patch to scene_composition.cpp for Hyper MAX in 16:9: background columns the game does not load in time and
# Arcade screens (prologue, map, victory, CONTINUE, GAME OVER). Applied by build_hypersfa.py.

STREAMED = """// Some stages keep the 8x8 tile layer wider than its video memory (512 pixels) and load it by
// columns as the camera moves ($0A2984-$0A2C08), only to just past the 4:3: in 16:9 the sides were empty.
// The side columns are read straight from the stage map, with the same math as that routine.
// The classic stages (Alpha 1 and 2: $FF7E10 = 0) do the same in $07FD2E-$07FFB2, with maps of their own in the main program.
static void StreamedStageTile(const std::vector<uint8_t> &program,const std::vector<uint8_t> &extension,cps2recomp::Machine &m,int mode,int column,int row,int nativeX,uint16_t &code,uint16_t &attr){
    const int near=int16_t(m.Read16(0xff8222))+nativeX;                 // position of the layer in the stage
    const int wx=column*8+((near-column*8+256)&~511),wy=(row*8)&511;    // the video memory repeats every 512
    const int screen=mode==2?((wx&0x300)>>8)|((wy&0x100)>>6):(wx&0x7f00)>>8;
    const uint32_t block=m.Read8(0xff31c8u+uint32_t(screen^1));
    const int game=m.Read8(0xff4201);
    const bool classic=!m.Read8(0xff7e10)&&(game==1||game==4);          // Versus and Training
    const auto &data=classic?program:extension;
    const auto word=[&](uint32_t at){if(!classic)at-=0x410000;return at+1<data.size()?uint16_t(data[at]<<8|data[at+1]):uint16_t(0);};
    const uint32_t chunk=word((classic?0x14e8e0u:0x410000u)+block*128+((wx&0xe0)>>1)+((wy&0xe0)>>4));
    const uint32_t tile=(classic?0x14ebe0u:0x413b80u)+chunk*64+uint32_t(column&3)*16+uint32_t(row&3)*4;
    attr=word(tile);code=word(tile+2);
}

"""

SCREENS = """// Arcade screens in 16:9 for Hyper MAX: the rules are the ones the Anthology already uses in Alpha 3 Upper
// (upper_scene_layout.h), with HSFA's tiles. Victory and CONTINUE: vertical texts at the edges and stretched bands.
static bool HyperMaxVersusFade(uint32_t tile,uint16_t attr);
static bool HyperMaxCover(uint32_t tile,uint16_t attr){
    return ((attr&31)==28&&tile==0x0a261)||HyperMaxVersusFade(tile,attr);
}
static int HyperMaxPlateEdge(uint32_t tile,uint16_t attr,int x){
    const unsigned palette=attr&31;
    if(palette==27&&((tile==0x0a324&&x==32)||(tile==0x3f6d2&&x==48)))return -4;
    if(palette==27&&((tile==0x0a324&&x==336)||(tile==0x3f6d2&&x==320)))return 4;
    if(palette==30&&tile==0x020ef&&x==0)return -4;                       // CONTINUE band
    return 0;
}
static bool HyperMaxQuoteSide(uint32_t tile,unsigned palette){
    return palette==27&&(tile==0x3f6d1||tile==0x3f6d3||(tile>=0x6b8a0&&tile<=0x6b8c3));
}
// Victory art that in 4:3 ends cut at an edge: moved to the new edge so the cut does not show.
static int HyperMaxArtShift(unsigned character){
    switch(character){
    case 0x06:case 0x07:case 0x08:case 0x14:case 0x18:case 0x1d:return -wideSide;   // Sodom, Guy, Birdie, Honda, Karin
    case 0x05:case 0x09:case 0x0f:case 0x26:return wideSide;                         // Adon, Rose, Dhalsim, Eagle
    }
    return 0;
}
static int HyperMaxWinnerShift(cps2recomp::Machine &m){
    const unsigned winner=m.Read16(0xff813a);
    return winner==0x8400||winner==0x8800?HyperMaxArtShift(m.Read8(0xff0000u+winner+0x117)):0;
}
// The same in the prologue, where the art ends behind the vertical title on the right, which goes to the new edge.
static int HyperMaxPrologueShift(cps2recomp::Machine &m){
    switch(m.Read8(m.Read8(0xff80a9)&1?0xff8517:0xff8917)){
    // Birdie, M.Bison, Sagat, Dan, Rolento, Zangief, R.Mika, Vega, T.Hawk
    case 0x08:case 0x0a:case 0x0b:case 0x0c:case 0x0e:case 0x10:case 0x1a:case 0x1c:case 0x23:return wideSide;
    }
    return 0;
}
// CONTINUE band ("29 30 31..."): tens and units are two pieces at the same position. The count goes on to the left.
static int continueUnit=0,continueTen=-1;
static uint32_t HyperMaxStripTile(uint32_t tile,int cell){
    const int number=(continueTen<0?0:continueTen*10)+continueUnit+cell;
    if(continueTen<0)return 0x69a50+uint32_t(((continueUnit+cell)%10+10)%10);
    return number<0?0u:0x69a40+uint32_t(number/10);
}
static int HyperMaxContinueEdge(uint32_t tile,uint16_t attr,int x){
    cps2recomp::hypersfaEdgeTile=nullptr;
    if((attr&31)==30&&x>=0&&x<16&&tile>=0x69a40&&tile<0x69a5a&&(tile&15)<10){
        if(tile>=0x69a50){continueUnit=int(tile&15);continueTen=-1;}
        else continueTen=int(tile&15);
        cps2recomp::hypersfaEdgeTile=HyperMaxStripTile;
        return -5;
    }
    return HyperMaxPlateEdge(tile,attr,x);
}
// The VS green curtain as it dissolves over the stage: besides the solid pieces, all those of the dither pattern.
// From $6D8ED on they are the title's letters, which keep their size.
static bool HyperMaxVersusFade(uint32_t tile,uint16_t attr){
    return Alpha3VersusWipe(tile,attr)||((attr&31)==30&&(tile==0x69090||(tile>=0x6ca00&&tile<0x6d8ed)||
        (tile>=0x6b4c0&&tile<0x6b500)||(tile>=0x3f6a0&&tile<0x3f6d0)));
}
// A second player joins. The words come from beyond the 4:3 edge; the orange band that brings them to the select screen
// covers the whole width, and there CHALLENGER and a space (tile 0) go round at the bottom instead of the title.
static bool HyperMaxChallenger(uint32_t tile){return tile>=0x69b30&&tile<=0x69b7e;}
// When it happens in a fight, dark bands close in first from above and below.
static bool HyperMaxChallengerDark(uint32_t tile,uint16_t attr){return (attr&31)==30&&tile>=0x6b4c0&&tile<0x6b500;}
static bool HyperMaxChallengerBand(uint32_t tile,uint16_t attr){
    return ((attr&31)==29&&tile>=0x6b4c4&&tile<=0x6b4c7)||HyperMaxChallengerDark(tile,attr);
}
static std::span<const uint32_t> HyperMaxSelectRibbon(uint32_t tile,uint16_t attr,int y){
    static constexpr auto word=[]{std::array<uint32_t,16> t{};for(unsigned n=0;n<15;++n)t[n]=0x69b70+n;return t;}();
    if((attr&31)==29&&y==208&&tile>=word[0]&&tile<=word[14])return word;
    return alpha3_scene::ribbon<alpha3_scene::Art::Hyper>(tile,attr,y);
}
// ROUND band: besides the middle line, already stretched, its solid blue pieces. It rises from below, so it applies
// to the whole screen.
static int HyperMaxBandEdge(uint32_t tile,uint16_t attr,int x){
    // 0x6b400: the black bar FIGHT turns into
    if((attr&31)==30&&(tile==0x020ef||(tile>=0x6b400&&tile<=0x6b423))&&(x==0||x==368))return x?4:-4;
    return alpha3_scene::announcementBandEdge(tile,attr,x);
}
static int HyperMaxQuoteShift(uint32_t tile,unsigned palette,int nativeX){
    if(HyperMaxQuoteSide(tile,palette))return nativeX<sourceWidth/2?-wideSide:wideSide;
    return palette==28&&tile!=0x0a261&&nativeX>=336?wideSide:0;               // vertical texts on the right
}
// Dialogues before and after a fight: the two dark bands cross the whole screen and the faces go with the edges. The
// bands' pattern repeats every four tiles. The faces are actors $0E, type 6, with up to four palettes each; the one that
// stops on the left is above. Bison's aura as he comes in, before them, uses the same palettes.
static bool HyperMaxDialogueBand(uint32_t tile,uint16_t attr){
    return (attr&31)==31&&tile>=0x6b5c4&&tile<=0x6b5e7&&(tile&15)>=4&&(tile&15)<=7;
}
struct HyperMaxFace{unsigned set;int x;};
static std::array<HyperMaxFace,2> dialogueFaces;
static int dialogueFaceCount=0;
static bool HyperMaxDialogueFace(uint16_t attr,int priority,int x,int y){
    if(priority!=7||(y>=64&&y<128))return false;
    for(int n=0;n<dialogueFaceCount;++n)
        if(((attr&31)-dialogueFaces[n].set)<4&&std::abs(((x+8-dialogueFaces[n].x+512)&1023)-512)<96)return true;
    return false;
}
// Called after each frame: the sprites it leaves ready are the ones of the next, and the actors are still those.
static void HyperMaxScanDialogue(cps2recomp::Machine &m){
    dialogueFaceCount=0;
    if(m.Read16(0xff8000)!=2||m.Read16(0xff8004)!=4||m.Read16(0xff8008)!=6)return;
    for(uint32_t a=0xffb000;a<0xffc000&&dialogueFaceCount<2;a+=0x80)
        if(m.Read8(a+1)&&m.Read8(a+3)==0x0e&&m.Read8(a+2)==6)
            dialogueFaces[dialogueFaceCount++]={m.Read8(a+0xc)&31u,int16_t(m.Read16(a+0x12))};
}
static uint32_t HyperMaxBandTile(uint32_t tile,int cell){return (tile&~3u)|((tile+unsigned(cell))&3u);}
static int HyperMaxDialogueEdge(uint32_t tile,uint16_t attr,int x){
    const bool band=HyperMaxDialogueBand(tile,attr);
    cps2recomp::hypersfaEdgeTile=band?HyperMaxBandTile:nullptr;
    return band&&x==0?-4:band&&x==sourceWidth-16?4:0;
}
// Endings. The scenes in a stage have the stage's sides; the pictures (video pages $91xx) are 384 pixels wide and what is
// beside them in the map is another picture: their sides are mirrored, and the actors are drawn over them as they are.
static bool HyperMaxEnding(cps2recomp::Machine &m){return m.Read16(0xff8000)==2&&m.Read16(0xff8004)==10;}
static bool HyperMaxEndingPicture(cps2recomp::Machine &m){return (m.cpsA[1]>>8)==0x91;}
static int HyperMaxTextBox(uint32_t tile,uint16_t attr,int x){
    if((attr&31)!=0x1d||tile<0x8c000||tile>0x8c033)return 0;
    return x==0?-4:x==sourceWidth-16?4:0;
}
// Some of those pictures have sprites that end cut at the 4:3 edge too. Each sprite of the frame is marked with how far it
// moves and whether it is mirrored beyond the edge:
//   - faces that come in from one side and stop at $40 or $140 go with that edge
//   - backdrops made of sprites (the first ones of the list, up to those that cover both edges) are mirrored
//   - figures cut at one edge go with it; cut at both, they are mirrored
//   - Bison coming apart is mirrored, and the light when he breaks is stretched from the center
//   - the closing drawing, over a stage, goes with the edge where it ends cut
struct HyperMaxPlates{int rays=-1;bool dark=false;};
static HyperMaxPlates endingPlates;
static std::array<int8_t,0x400> endingShift;
static std::array<bool,0x400> endingMirror;
static bool HyperMaxEndingText(uint32_t tile){return (tile>=0x69200&&tile<0x69400)||(tile>=0x8c000&&tile<=0x8c033);}
static int HyperMaxEndingMove(uint32_t,uint16_t,int entry){return endingShift[unsigned(entry)&0x3ff];}
static bool HyperMaxMirrored(int entry){return endingMirror[unsigned(entry)&0x3ff];}
static bool HyperMaxRays(uint32_t,uint16_t attr){return endingPlates.rays==(attr&31);}
// The FIGHT lines stay whole for 3 frames after the fight starts (ff800c goes from 4 to 6).
static bool hyperMaxFightSign=false;
static int fightSignLeft=0,mapFrames=0;
static void HyperMaxScanFightSign(cps2recomp::Machine &m){
    int &left=fightSignLeft;
    const unsigned step=m.Read16(0xff8004)==4&&m.Read16(0xff8008)==6?m.Read16(0xff800c):0u;
    if(step==4)left=2;else if(step!=6)left=0;
    hyperMaxFightSign=step==4||(step==6&&left>0&&left--);                // it applies to the next frame
}
// Called after each frame: the sprites it leaves ready are the ones of the next, and the actors are still those.
static std::array<int8_t,32> endingWalked{};                             // actors that came in from the left (-1) or the right (1)
static std::array<uint8_t,0x2000> endingBefore{};
static void HyperMaxScanEnding(cps2recomp::Machine &m){
    auto &walked=endingWalked;auto &before=endingBefore;
    const uint8_t *list=m.ObjectsToCome();
    // Charlie in his plane, in Yun's ending: the picture above the text
    cps2recomp::hypersfaPictureLines=HyperMaxEnding(m)&&m.Read8(0xff81c9)==0x2d&&(m.Read16(0xff4132)&0xff)==0x91&&
        m.Read16(0xff8292)==0x180&&std::abs(int(m.Read16(0xff8296))-0x10)<=4?128:0;
    if(!HyperMaxEnding(m)){endingPlates={};endingShift.fill(0);endingMirror.fill(false);walked.fill(0);before.fill(0);return;}
    // When the scene changes, the last one's sprites stay for a frame: with what was decided for them
    if(std::memcmp(list,before.data(),before.size())==0)return;
    std::memcpy(before.data(),list,before.size());
    endingPlates={};endingShift.fill(0);endingMirror.fill(false);
    const auto palettes=[](int first,int count){uint32_t set=0;for(int n=0;n<count;++n)set|=1u<<((first+n)&31);return set;};
    const auto rows=[](unsigned set){int n=0;for(;set;set&=set-1)++n;return n;};
    const bool guest=m.Read8(0xff81c9)>=0x26,picture=(m.Read16(0xff4132)&0xff)==0x91;      // guest: Eagle, Maki, Yun and Ingrid
    struct Face{uint32_t set;int shift,left,right;};
    std::vector<Face> faces,big,walkers;                                        // big: the ones of a picture, with palettes of their own
    uint32_t people=0,drawing=0,melting=0;
    int aside=0;
    unsigned panels=32;
    for(uint32_t a=0xffb000;a<0xffc000;a+=0x80){
        auto &side=walked[(a-0xffb000)/0x80];
        if(!m.Read8(a+1)||!m.Read8(a+5)||m.Read8(a+3)!=0x49)side=0;
        if(!m.Read8(a+1)||!m.Read8(a+5))continue;                        // $5: 0 until its scene comes
        const unsigned kind=m.Read8(a+3),type=m.Read8(a+2),number=m.Read8(a+0x71);
        const int palette=m.Read8(a+0xc)&31,x=int16_t(m.Read16(a+0x12)),stop=int16_t(m.Read16(a+0x72));
        if(kind==0x4b)people|=palettes(palette,2);
        if(kind==0x4f&&type==4&&number==0x0a)panels=unsigned(palette+6)&31;    // black at both sides
        if((kind==0x4a||(kind==0x49&&type==0x91))&&(stop==0x40||stop==0x140)&&x>-64&&x<sourceWidth+64)
            faces.push_back({palettes(palette,4),stop==0x40?-wideSide:wideSide,x-72,x+72});
        if(kind==0x4e||(guest&&kind==0x49&&type==0x80))drawing|=palettes(palette,8);
        if(kind==0x4e&&picture&&x==stop&&x!=192)aside=192-x;             // the closing drawing, already moved by the game
        if(kind!=0x49)continue;
        if((type&0x80)&&type!=0x91&&(stop==0x40||stop==0x140))big.push_back({0,stop==0x40?-wideSide:wideSide,x-88,x+88});
        // Small figures that walk into a picture start at the new edge, and are in their place when they stop
        if((type&0x80)&&stop>0x40&&stop<0x140){
            if(!side)side=x<=0?-1:x>=sourceWidth?1:0;
            const int way=side<0?stop+wideSide:sourceWidth+wideSide-stop;
            if(side)walkers.push_back({0,side*wideSide*std::clamp(side<0?stop-x:x-stop,0,way)/way,x-64,x+64});
        }
        if(type==0&&(number>=0x44&&number<=0x46||((number==0x42||number==0x43)&&m.Read16(0xff8292)==0x80)))endingPlates.dark=true;
        if(type==0x1f&&number==0x22)melting|=palettes(palette+11,4);
        if(type==0&&number==0x1a)endingPlates.rays=(palette+6)&31;
    }
    struct Sprite{int entry,from,to,top,bottom;unsigned set;};
    std::vector<Sprite> sprites;                                         // in the picture, without faces nor texts
    const int offsetX=m.objectRegs[4],offsetY=m.objectRegs[5];
    for(int n=0;n<0x400;++n,list+=8){
        const unsigned x=list[0]<<8|list[1],y=list[2]<<8|list[3],code=list[4]<<8|list[5],attr=list[6]<<8|list[7];
        if(y>=0x8000||attr>=0xff00)break;
        if((attr&31)==panels){endingMirror[n]=true;continue;}
        if((!picture&&(x>>13&7)!=7)||HyperMaxEndingText(code|(y&0x6000)<<3|((y&0x1000)?0x40000:0)|(x&0xc00)<<8))continue;
        const int from=NativeObjectX(int(x),uint16_t(attr),offsetX);
        const unsigned set=attr&31;
        const auto face=std::find_if(faces.begin(),faces.end(),[&](const Face &f){return (f.set>>set&1)&&from+8>=f.left&&from+8<f.right;});
        if(face!=faces.end()){endingShift[n]=int8_t(face->shift);continue;}
        const int top=((int(y)+((attr&0x80)?offsetY:0)+64-offsetY)&0x3ff)-64;
        const Sprite s{n,from,from+16*int((attr>>8&15)+1),top,top+16*int((attr>>12&15)+1),set};
        if(s.bottom>4&&s.top<124&&s.to>-64&&s.from<sourceWidth+64)sprites.push_back(s);
    }
    if(endingPlates.dark)return;                                         // its rocks end where it turns black
    const int art=HyperMaxArtShift(m.Read8(0xff81c9));
    if(drawing&&(!picture||(aside&&art))){
        const int shift=picture?art+aside:art;
        for(const auto &s:sprites)if(drawing>>s.set&1)endingShift[s.entry]=int8_t(shift);
        return;
    }
    const auto touched=[](const Sprite &s){unsigned set=0;for(int row=0;row<8;++row)if(s.top<=16*row+8&&s.bottom>16*row+8)set|=1u<<row;return set;};
    unsigned left=0,right=0;
    size_t backdrop=0;
    for(size_t n=0;n<sprites.size()&&!backdrop;++n){
        if(sprites[n].from<=0&&sprites[n].to>0)left|=touched(sprites[n]);
        if(sprites[n].from<sourceWidth&&sprites[n].to>=sourceWidth)right|=touched(sprites[n]);
        if(left==255&&right==255)backdrop=n+1;
    }
    while(backdrop&&backdrop<sprites.size()&&sprites[backdrop].set==sprites[backdrop-1].set)++backdrop;   // the rest of it
    for(size_t n=0;n<sprites.size();++n)if(n<backdrop||(melting>>sprites[n].set&1))endingMirror[sprites[n].entry]=true;
    if(melting||!picture)return;
    std::vector<Sprite> figures;
    for(size_t n=backdrop;n<sprites.size();++n)if(!(people>>sprites[n].set&1))figures.push_back(sprites[n]);
    // What crosses the whole screen in front of the backdrop (a fence, Juli's console) is one more of them
    if(backdrop||guest)for(unsigned set=0;set<32;++set){
        uint32_t columns=0;
        for(const auto &s:figures)if(s.set==set)for(int at=std::max(0,s.from+8);at<std::min(sourceWidth,s.to);at+=16)columns|=1u<<(at/16);
        if(columns!=(1u<<sourceWidth/16)-1)continue;
        // Bison's shoulders go on past the edges
        if(!backdrop&&std::any_of(figures.begin(),figures.end(),[&](const Sprite &s){return s.set==set&&(s.from<0||s.to>sourceWidth);}))continue;
        std::erase_if(figures,[&](const Sprite &s){if(s.set==set)endingMirror[s.entry]=true;return s.set==set;});
    }
    if(guest&&!backdrop)return;
    // A big face goes with its edge. Its palettes are mixed in the list, and are not those of the figure next to it
    if(!big.empty()||!walkers.empty()){
        std::array<int,32> group{};
        std::array<size_t,32> start{},end{};
        for(int set=0;set<32;++set)group[set]=set;
        for(size_t n=0;n<figures.size();++n){const unsigned set=figures[n].set;if(!end[set])start[set]=n;end[set]=n+1;}
        for(int a=0;a<32;++a)for(int b=0;b<32;++b)
            if(end[a]&&end[b]&&group[a]!=group[b]&&start[a]<end[b]&&start[b]<end[a]){
                const int old=group[b];
                for(auto &g:group)if(g==old)g=group[a];
            }
        for(int g=0;g<32;++g){
            int from=0x7fff,to=-0x7fff;
            for(const auto &s:figures)if(group[s.set]==g){from=std::min(from,s.from);to=std::max(to,s.to);}
            if(from>=to)continue;
            const auto take=[&](int shift){
                std::erase_if(figures,[&](const Sprite &s){if(group[s.set]==g)endingShift[s.entry]=int8_t(shift);return group[s.set]==g;});
            };
            const auto walker=std::find_if(walkers.begin(),walkers.end(),[&](const Face &f){return from>=f.left&&to<=f.right;});
            const auto face=std::find_if(big.begin(),big.end(),[&](const Face &f){
                return from>=f.left&&to<=f.right&&(f.shift<0?from<=0:to>=sourceWidth);});
            if(walker!=walkers.end())take(walker->shift);
            else if(face!=big.end())take(face->shift);
        }
    }
    // Two figures with a gap between them are looked at one by one
    std::array<bool,sourceWidth/16> covered{};
    for(const auto &s:figures)for(int at=std::max(0,s.from);at<std::min(sourceWidth,s.to);at+=8)covered[at/16]=true;
    int gap=sourceWidth+64;
    const auto first=std::find(covered.begin(),covered.end(),true);
    const auto hole=std::find(first,covered.end(),false);
    if(hole!=covered.end()&&std::find(hole,covered.end(),true)!=covered.end())gap=int(hole-covered.begin())*16;
    for(int part=0;part<2;++part){
        unsigned cut[2]{},beyond[2]{};
        const auto mine=[&](const Sprite &s){return (s.from>=gap)==(part==1);};
        for(const auto &s:figures)if(mine(s)){
            if(s.from<=0&&s.to>0)cut[0]|=touched(s);
            if(s.from<0)beyond[0]|=touched(s);
            if(s.from<sourceWidth&&s.to>=sourceWidth)cut[1]|=touched(s);
            if(s.to>sourceWidth)beyond[1]|=touched(s);
        }
        const int atLeft=rows(cut[0]&~beyond[0]),atRight=rows(cut[1]&~beyond[1]);
        const bool mirrored=backdrop?atLeft>1&&atRight>1:atLeft>6||atRight>6;
        const int shift=!backdrop||mirrored?0:atLeft>3?-wideSide:atRight>3?wideSide:0;
        for(const auto &s:figures)if(mine(s)){
            if(mirrored)endingMirror[s.entry]=true;
            endingShift[s.entry]=int8_t(shift);
        }
    }
}

"""

TILE_OLD = """    v.tileOverride=[=](int plane,int,int,int x,uint16_t &code,uint16_t &attr){
        // Chun-Li's market stall"""
TILE_NEW = """    const int streamedMode=game.data().hyperMax?machine.Read8(0xff8202):0;
    const auto &extension=game.data().external.program;
    const auto &program=game.data().rom.program;
    v.tileOverride=[=,&machine,&extension,&program](int plane,int column,int tileRow,int x,uint16_t &code,uint16_t &attr){
        bool streamed=false;
        if(plane==0&&(streamedMode==2||streamedMode==4)){
            const auto oldCode=code,oldAttr=attr;
            StreamedStageTile(program,extension,machine,streamedMode,column,tileRow,x-side,code,attr);
            streamed=code!=oldCode||attr!=oldAttr;
        }
        // Chun-Li's market stall"""

EDITS = [
    # Hyper MAX covers the whole stage (hyperMaxTravel): the drawing uses the same limits and fills the gaps
    ("""    const auto stageEnds=dhalsimWide
        ? arena::battleTravel(stage,false,false,false)
""", """    const auto stageEnds=game.data().hyperMax
        ? arena::hyperMaxTravel(stage,false)
        : dhalsimWide
        ? arena::battleTravel(stage,false,false,false)
"""),
    ("scroll=shift;\n    std::array<uint16_t,3> zero;",
     "scroll=shift;\n    v.wide.fillHoles=game.data().hyperMax&&machine.Read16(0xff8004)==4;\n    if(v.wide.fillHoles)v.wide.coverObject=HyperMaxChallengerDark;\n    std::array<uint16_t,3> zero;"),
    ("        }else if(s.far1>s.far0){\n", "        }else if(s.far1>s.far0&&!(game.data().hyperMax&&backdrop==2)){\n"),
    # Akuma's cave: the far plates are narrower; they only move inside what is drawn while the camera goes from
    # end to end
    ("""        // Sagat's statue spans the two draw planes.""", """        if(game.data().hyperMax&&backdrop==2&&hi>lo&&to>from){
            const cps2recomp::wide::Ends drawn{50,92};
            const int first=lo+side+drawn.left,last=hi-side-drawn.right;
            const int inner=first+std::clamp(camera-from,0,to-from)*(last-first)/(to-from);
            const auto plate=[&](int range){
                return cps2recomp::wide::FarScroll(range,hi-lo,inner,lo,hi,first,last,side,drawn)-(inner-camera)*range/(hi-lo);
            };
            v.wide.scroll[0]=plate(s.back1-s.back0)-16;
            v.wide.scroll[2]=plate(s.far1-s.far0)+30; // the ceiling ends 30 pixels before the edge
        }
        // Sagat's statue spans the two draw planes."""),
    ("""            const int progress=std::clamp(camera-412,0,84);
            v.wide.scroll[0]=-84-progress*30/84;
""", """            const int progress=std::clamp(camera-412,0,84);
            v.wide.scroll[0]=-84-(game.data().hyperMax?std::clamp(camera-320,0,216)*30/216:progress*30/84);
"""),
    # Hit sparks: they use the HUD's colors, but not its tiles ($68000 and up). Without this they were drawn with the
    # HUD, which only exists inside the 4:3, and were cut at the sides.
    ("""        if(hyperMax&&hyper_max_hud::fighterObject(tile,attr))return false;
""",
     """        if(hyperMax&&hyper_max_hud::fighterObject(tile,attr))return false;
        if(hyperMax&&tile<0x68000&&(attr&31)!=alpha3AnnouncementPalette)return false;
        if(dialogue&&(HyperMaxDialogueBand(tile,attr)||
           HyperMaxDialogueFace(attr,(x>>13)&7,NativeObjectX(x,attr,regX),((y+((attr&0x80)?regY:0)+64-regY)&0x3ff)-64)))return false;
"""),
    ("""    const bool hyperMax=game.data().hyperMax;
    auto isHud=""",
     """    const bool hyperMax=game.data().hyperMax;
    const unsigned dialogueStep=machine.Read16(0xff800c);
    const bool dialogue=hyperMax&&machine.Read16(0xff8000)==2&&machine.Read16(0xff8004)==4&&machine.Read16(0xff8008)==6&&
        (dialogueStep==2||dialogueStep==12);
    auto isHud="""),
    ("if(isHud(tile,attr,x,y)){hasHud=true;return false;}const unsigned set=attr&31;",
     "if(isHud(tile,attr,x,y)){hasHud=true;return false;}const unsigned set=attr&31;"
     "if(dialogue){if(HyperMaxDialogueBand(tile,attr))return true;"
     "const int faceY=((y+((attr&0x80)?regY:0)+64-regY)&0x3ff)-64;"
     "if(HyperMaxDialogueFace(attr,(x>>13)&7,NativeObjectX(x,attr,regX),faceY)){x+=faceY<64?-wideSide:wideSide;return true;}}"),
    # Super backgrounds: a 384-pixel plate on layer 3, fixed on screen. It is enlarged to cover the 16:9.
    ("""    int regX=machine.objectRegs[4],regY=machine.objectRegs[5];
""",
     """    if(game.data().hyperMax&&machine.Read16(0xff8004)==4&&machine.Read16(0xff8008)==6&&machine.cpsA[11]<0x700&&
       (machine.cpsA[11]&255)==0&&uint16_t(machine.cpsA[10]+64)%sourceWidth==0&&uint16_t(machine.cpsA[10]+64)<0x800&&
       ((machine.cpsA[10]+64-machine.Read16(0xff8322))&0x3ff)!=0){
        v.wide.scroll[2]=0;
        v.wide.plateLayer=2;
        v.wide.plateSourceWidth=sourceWidth;
        v.wide.plateBottom=sourceHeight/2;
    }
    int regX=machine.objectRegs[4],regY=machine.objectRegs[5];
"""),
    ("""    if(wipe)v.wide.coverObject=Alpha3VersusWipe;
""",
     """    if(wipe)v.wide.coverObject=game.data().hyperMax?HyperMaxVersusFade:Alpha3VersusWipe;
"""),
    # the curtain behind the title, before the VS, covers the full width too
    ("    const bool wipe=versus&&m.Read16(0xff800c)>=2;\n",
     "    const bool wipe=versus&&(game.data().hyperMax||m.Read16(0xff800c)>=2);\n"),

    ("""        ((sub==4&&part==8)||(sub==0xE&&part<=2));""",
     """        ((sub==4&&part==8)||(sub==0xE&&part<=2)||(game.data().hyperMax&&(sub==6||(sub==4&&part==4&&m.Read16(0xff800c)>=4))));"""),
    ("""    auto *destination=frame.pixels.data()+line*wideWidth;
    v.RenderLine(line,destination);
""",
     """    auto *destination=frame.pixels.data()+line*wideWidth;
    if(game.data().hyperMax&&machine.Read16(0xff8004)==4&&machine.Read16(0xff8008)==4){
        // The VS green curtain opens over the stage: it covers the full width; the title keeps its place.
        v.placeObject=[=](uint32_t,uint16_t attr,int &x,int &){return !ParkedVersusTile(attr&31,NativeObjectX(x,attr,regX));};
        v.wide.coverObject=HyperMaxVersusFade;
        v.RenderLine(line,destination);
        return;
    }
    if(game.data().hyperMax&&machine.Read16(0xff8000)==2&&
       (machine.Read16(0xff8004)==6||(machine.Read16(0xff8004)==4&&machine.Read16(0xff8008)==8&&machine.Read16(0xff800c)>=6))){
        const int portrait=HyperMaxWinnerShift(machine);
        v.placeObject=[=](uint32_t tile,uint16_t attr,int &x,int &){
            const unsigned set=attr&31;
            if(set<0x10){x+=portrait;return true;}
            if(ParkedVersusTile(set,NativeObjectX(x,attr,regX)))return false;   // curtain letters, off screen
            x+=set>=0x10&&set<=0x1a?shift:HyperMaxQuoteShift(tile,set,NativeObjectX(x,attr,regX));
            return true;
        };
        v.wide.coverObject=HyperMaxCover;
        v.wide.repeatPanelEdge=machine.Read16(0xff8004)==6?HyperMaxContinueEdge:HyperMaxPlateEdge;
        v.RenderLine(line,destination);
        cps2recomp::hypersfaEdgeTile=nullptr;
        return;
    }
    if(dialogue)v.wide.repeatPanelEdge=HyperMaxDialogueEdge;
    v.RenderLine(line,destination);
    cps2recomp::hypersfaEdgeTile=nullptr;
"""),
    ("""    if(selection||versus){
        v.placeObjectKeepsY=true;
        v.placeObject=[&](uint32_t tile,uint16_t attr,int &x,int &){
            const unsigned palette = attr & 31;
            const int nativeX=NativeObjectX(x,attr,regX);
            if(wipe&&""", """    if((selection&&!mapStays)||versus){
        v.placeObjectKeepsY=true;
        v.placeObject=[&](uint32_t tile,uint16_t attr,int &x,int &){
            const unsigned palette = attr & 31;
            const int nativeX=NativeObjectX(x,attr,regX);
            if(wipe&&"""),
    ("""    if(selection)v.wide.ribbon=alpha3_scene::ribbon<alpha3_scene::Art::Hyper>;
    const int regX=m.objectRegs[4];
    bool shifted=false;
""",
     """    if(selection){v.wide.ribbon=HyperMaxSelectRibbon;v.wide.coverObject=HyperMaxChallengerBand;}
    const int regX=m.objectRegs[4];
    bool shifted=false;
    // When a second player joins on the map, it stays for three frames with the select screen's state
    if(row==0&&selection&&mapFrames)--mapFrames;
    const bool mapStays=selection&&mapFrames;
    const bool story=mapStays||(game.data().hyperMax&&m.Read16(0xff8000)==2&&m.Read16(0xff8004)==4&&m.Read16(0xff8008)==2);
    const bool map=mapStays||(story&&m.Read16(0xff800c)>=2),profile=story&&!map;
    if(!selection)mapFrames=map?4:0;
    if(story){
        const int portrait=profile?HyperMaxPrologueShift(m):0;
        v.wide.coverObject=HyperMaxVersusFade;
        v.wide.repeatPanelEdge=map?alpha3_scene::mapLineEdge<0x693ee>:HyperMaxPlateEdge;
        if(map)v.wide.ribbon=alpha3_scene::mapTicker<0x69560>;
        v.placeObjectKeepsY=true;
        v.placeObject=[=](uint32_t tile,uint16_t attr,int &x,int &){
            const unsigned set=attr&31;
            if(!HyperMaxChallenger(tile)&&ParkedVersusTile(set,NativeObjectX(x,attr,regX)))return false;
            if(profile)x+=set<0x10?portrait:HyperMaxQuoteShift(tile,set,NativeObjectX(x,attr,regX));
            // besides the portrait and the rival list, NEXT STAGE (14) and the vertical name (16) go to the left edge
            else x+=set==14||set==16?-wideSide:alpha3_scene::mapShift(set,wideSide);
            return true;
        };
    }
    const bool ending=game.data().hyperMax&&HyperMaxEnding(m);
    if(ending){
        const bool picture=HyperMaxEndingPicture(m);
        const bool leaving=m.Read16(0xff8008)==0||(m.Read16(0xff8008)==2&&m.Read16(0xff800c)<=2);
        // Sagat's camera goes on until the end of the stage, which is nearer here
        const int past=picture?0:std::clamp(int(int16_t(m.Read16(0xff8292)))-0x240,0,int(wideSide));
        const bool buddha=picture&&m.Read16(0xff8292)==0&&m.Read16(0xff8296)==0x200&&m.Read16(0xff8312)==0x200&&m.Read16(0xff8316)==0x100;
        cps2recomp::hypersfaMirrorSides=picture;
        v.wide.fillHoles=!picture;                 // stages that end before the new edge
        // Buddha's picture goes on to the right: it starts at the left edge, and only the last part is mirrored
        // Sagat's sunset is the end of the picture Ryu was in: its left side exists, with the rest of the sun
        const bool sunset=picture&&m.Read8(0xff81c9)==0x0b&&m.Read16(0xff8212)==0x80&&m.Read16(0xff8216)==0x110;
        cps2recomp::hypersfaMirrorLeft=buddha||sunset?0:wideSide;
        cps2recomp::hypersfaMirrorRight=buddha?432:wideSide+sourceWidth;
        if(buddha)for(auto &scroll:v.wide.scroll)scroll=-wideSide;
        if(past)for(auto &scroll:v.wide.scroll)scroll=past;
        cps2recomp::hypersfaDarkSides=endingPlates.dark&&picture&&!buddha;
        cps2recomp::hypersfaMirrorObject=HyperMaxMirrored;
        if(!buddha)v.wide.object=HyperMaxEndingMove;
        if(endingPlates.rays>=0)v.wide.coverObject=HyperMaxRays;
        v.wide.repeatPanelEdge=HyperMaxTextBox;
        v.placeObjectKeepsY=true;
        v.placeObject=[=,regY=m.objectRegs[5]](uint32_t tile,uint16_t attr,int &x,int &y){
            // The fight's bars stay for a frame or two, in their 4:3 place
            if(leaving&&(tile>=0x68000||(((x>>13)&7)==7&&((y+((attr&0x80)?regY:0)+64-regY)&0x3ff)-64<32&&
               (NativeObjectX(x,attr,regX)<48||NativeObjectX(x,attr,regX)>=320))))return false;
            if(buddha&&((x>>13)&7)==7&&!HyperMaxEndingText(tile))x-=wideSide;
            if(past&&!HyperMaxEndingText(tile))x+=past;
            return true;
        };
    }
    if(game.data().hyperMax&&m.Read16(0xff8000)==2&&m.Read16(0xff8004)==8)
        v.wide.repeatPanelEdge=alpha3_scene::gameOverEdge<alpha3_scene::Art::Hyper>;
"""),
    ("""    if(main==4||main==6){
""",
     """    // GAME OVER is one flat color per row: it continues to the sides
    const unsigned scene=m.Read16(0xff8004);
    cps2recomp::hypersfaMirrorSides=cps2recomp::hypersfaDarkSides=false;
    cps2recomp::hypersfaMirrorObject=nullptr;
    if(main==4||main==6||(game.data().hyperMax&&main==2&&(scene==8||scene==12))){
"""),
    ("            if(battleStep==4&&line>=68&&line<156)v.wide.repeatPanelEdge=alpha3_scene::announcementBandEdge;\n",
     "            if(battleStep==4&&hyperMax)v.wide.repeatPanelEdge=HyperMaxBandEdge;\n"
     "            else if(battleStep==4&&line>=68&&line<156)v.wide.repeatPanelEdge=alpha3_scene::announcementBandEdge;\n"),
    # the HUD rows are drawn separately: the band crosses them as it leaves
    ("""        if(wide){
            v.wide.side=wideSide;
            v.placeObject=""", """        if(wide){
            v.wide.side=wideSide;
            if(battleStep==4)v.wide.repeatPanelEdge=HyperMaxBandEdge;
            v.placeObject="""),
    # with a white screen (FIGHT flash) the life bar is white too
    ("const bool shade=live(x)&&line>=fillTop&&line<fillBottom;",
     "const bool shade=live(x)&&line>=fillTop&&line<fillBottom&&(strip[x]&0xffffffu)<0xf8f8f8u;"),
    ("""    authenticIntro=UsesAuthenticIntro(game);
    auto out=game.step(pads);
""",
     """    authenticIntro=UsesAuthenticIntro(game);
    auto out=game.step(pads);
    if(game.data().hyperMax){HyperMaxScanEnding(m);HyperMaxScanFightSign(m);HyperMaxScanDialogue(m);}
"""),
    # JULI&JUNI's name is a dot wider than the others: its first letters stayed behind. And in SAIKYO mode
    # the names use color set $17
    ("((nativeX<48||nativeX>=320)&&((attr&31)<0x15||(attr&31)==0x16))",
     "((nativeX<48||nativeX>=((attr&31)>=0x16?304:320))&&((attr&31)<0x15||(attr&31)==0x16||(attr&31)==0x17))"),
    # a sign's letters wait beyond the 4:3 edge: a corner of the K was seen over the life bar
    ("                const int top=((y+16-((attr&0x80)?0:regY))&0x3ff)-16;\n",
     "                if(battleStep!=4&&(attr&31)==30&&(nativeX<=-16||nativeX>=sourceWidth))return false;\n"
     "                const int top=((y+16-((attr&0x80)?0:regY))&0x3ff)-16;\n"),
    # and its pieces beyond the 4:3 edge are part of it: they hid the ones that continue it
    ("            currentHudObject=nativeX>-16&&nativeX<sourceWidth&&isHud(tile,attr,x,y);\n",
     "            const bool ribbon=hyperMax&&wide&&(attr&31)==30&&((tile>=0x6961a&&tile<=0x6961f)||(tile>=0x6960b&&tile<=0x6960d));\n"
     "            currentHudObject=(ribbon||(nativeX>-16&&nativeX<sourceWidth))&&isHud(tile,attr,x,y);\n"),
    # the KNOCK OUT ribbon also reaches the edge while the WIN sign lasts (ff800c = 10), and the FIGHT lines
    # in the first frames of the fight (ff800c = 6), when they are still on screen
    ("wide&&(battleStep==4||battleStep==8);", "wide&&(battleStep==4||battleStep==8||(hyperMax&&(battleStep==10||hyperMaxFightSign)));"),
    # the announcement of a second player belongs to the whole screen, not to the HUD
    ("        if(hyperMax&&hyper_max_hud::fighterObject(tile,attr))return false;",
     "        if(hyperMax&&(attr&31)==30&&(HyperMaxChallenger(tile)||HyperMaxChallengerDark(tile,attr)))return false;\n        if(hyperMax&&hyper_max_hud::fighterObject(tile,attr))return false;"),
    ("hasHud=true;return false;}const unsigned set=attr&31;",
     "hasHud=true;return false;}const unsigned set=attr&31;if(hyperMax&&set==30&&(HyperMaxChallenger(tile)||HyperMaxChallengerDark(tile,attr)))return true;"),
    # Sprites that belong to a background layer move with it (operation SubtractLayer of edge_sites.py)
    ("constexpr int meterFirstRow = 200;\n", """constexpr int meterFirstRow = 200;
// The same adjustment DrawSceneLine gives each layer, except where the layer is a plate enlarged to fill the screen.
int HyperMaxLayerOffset(cps2recomp::M68K &c,uint32_t layer,uint32_t actor){
    auto &bus=c.bus;
    if(bus.Read16(0xff8004)!=4||bus.Read16(0xff8008)!=6)return 0;
    const int stage=bus.Read16(0xff8100)/2,backdrop=arena::alpha3Backdrop(stage);
    if(stage==11||stage==35||backdrop==2||backdrop==22)return 0;
    int index=-1;
    for(unsigned i=0;i<std::size(numbers);++i)if(numbers[i]==backdrop)index=int(i);
    const int camera=bus.Read16(0xff82a2),lo=bus.Read16(0xff82c4),hi=bus.Read16(0xff82c6);
    if(index<0||hi<=lo)return 0;
    const auto travel=arena::hyperMaxTravel(stage,false);
    const int side=travel.wing;
    const cps2recomp::wide::Ends ends{travel.left,travel.right};
    const auto &s=stages[index];
    int range=layer==0xff8200?s.back1-s.back0:layer==0xff8300?s.far1-s.far0:0;
    // Dan's stage: the houses, between the fence and the sky, work out their own place on the screen (68% of the camera)
    if(!layer&&stage==12&&bus.Read8(actor+8)==2&&bus.Read8(actor+9)==0x14&&bus.Read16(actor+2)==0x0102)range=(hi-lo)*68/100;
    if(range<=0)return 0;
    const int shift=hi>=lo+2*side?cps2recomp::wide::ViewShift(camera,lo,hi,side,ends):0;
    return cps2recomp::wide::FarScroll(range,hi-lo,camera,lo,hi,lo+side+ends.left,hi-side-ends.right,side,ends)-shift;
}
const bool layerOffsetReady=(arena::layerOffset=HyperMaxLayerOffset,true);
"""),
]


# For the rewind (rewind.h): what the drawing remembers from one frame to the next, and a step without drawing that leaves it,
# and the game, as if it had been drawn.
KEPT = """
namespace alpha {
template <class Use> static void HyperMaxKept(Use &&use){
    use(dialogueFaces);use(dialogueFaceCount);use(endingPlates);use(endingShift);use(endingMirror);use(endingWalked);use(endingBefore);
    use(fightSignLeft);use(hyperMaxFightSign);use(cps2recomp::hypersfaPictureLines);
}
std::vector<uint8_t> hypersfaSceneSave(){
    std::vector<uint8_t> out;
    HyperMaxKept([&](auto &v){const auto *p=reinterpret_cast<const uint8_t *>(&v);out.insert(out.end(),p,p+sizeof v);});
    return out;
}
void hypersfaSceneLoad(const std::vector<uint8_t> &in){
    size_t at=0;
    HyperMaxKept([&](auto &v){std::memcpy(&v,in.data()+at,sizeof v);at+=sizeof v;});
}
// What changes while drawing, and cannot be worked out without it
std::array<int,3> hypersfaSceneNote(){return {mapFrames,continueUnit,continueTen};}
void hypersfaSceneNote(const std::array<int,3> &n){mapFrames=n[0];continueUnit=n[1];continueTen=n[2];}
rhk::net::Output hypersfaBlindStep(NativeGame &game,rhk::net::Pads pads){
    const bool wide=game.wideGameplay();
    if(UsesAuthenticIntro(game))game.wideGameplay(false);
    auto out=game.step(pads);
    game.wideGameplay(wide);
    auto &m=game.machine();
    HyperMaxScanEnding(m);HyperMaxScanFightSign(m);HyperMaxScanDialogue(m);
    return out;
}
}
"""


# The engine's list of name sprites lacks Shin Akuma's: in 16:9 only half of his name went with the edge. These complete it,
# checked with the 128 fighter numbers.
NAME_OLD = "if(top<24&&(hyper_max_hud::nameGlyph(tile,attr)||\n"
NAME_NEW = ("if(top<24&&(hyper_max_hud::nameGlyph(tile,attr)||((attr&31)==22&&((tile>=0x6b7e4&&tile<0x6b810)||"
            "(tile>=0x6c420&&tile<0x6c438)||(tile>=0xbc6ce&&tile<0xbc6df)))||\n")


def apply(text, fail):
    """Returns the changed source; calls fail(message) if the repo no longer matches."""
    def replace(old, new):
        nonlocal text
        if text.count(old) != 1:
            fail("the repo's scene_composition.cpp changed; cannot apply the 16:9 patch: " + old.strip().splitlines()[0])
        text = text.replace(old, new)

    replace(TILE_OLD, TILE_NEW)
    start = text.index("bool streamed=false;")
    end = text.index("        return false;\n    };", start)
    text = text[:end] + "        return streamed;\n    };" + text[end + len("        return false;\n    };"):]
    plate = "        v.wide.plateSourceWidth=464;\n        v.wide.plateBottom=144;\n"
    replace(plate, plate + "        v.wide.fillHoles=true; // the mountains in the background end before the left edge\n")
    for old, new in EDITS:
        replace(old, new)
    replace('#include "wide_rules.h"\n', '#include "wide_rules.h"\n#include <array>\n#include <cstdint>\n#include <cstring>\n#include <vector>\nnamespace cps2recomp { extern uint32_t (*hypersfaEdgeTile)(uint32_t, int); extern bool hypersfaMirrorSides,hypersfaDarkSides,(*hypersfaMirrorObject)(int); extern int hypersfaMirrorLeft,hypersfaMirrorRight,hypersfaPictureLines; }\n')
    declared = "static bool Alpha3VersusWipe(uint32_t tile,uint16_t attr);\nstatic bool ParkedVersusTile(unsigned palette,int nativeX);\n"
    replace("static void DrawSceneLine(", STREAMED + declared + SCREENS + "static void DrawSceneLine(")
    replace(NAME_OLD, NAME_NEW)
    return text + KEPT


TRAVEL = """// Hyper MAX: the sides of the stages are read from the map (StreamedStageTile) and the remaining gaps are filled
// (fillHoles), so no arena needs shortened limits: the camera covers the same ground as in the arcade.
inline Ends hyperMaxTravel(int stage,bool){
    if(alpha3Backdrop(stage)==2)return {8,0}; // Akuma's cave starts 8 pixels later
    if(stage==11)return {0,40};               // Sagat's statue ends earlier
    if(stage==28)return {32,32};              // Vega's columns end before the sky behind them
    return {0,0};
}
}
"""


# Operations needed by the sites in edge_sites.py
EDGE_OPS = [
    ("struct Ends {int left=0,right=0;static constexpr int wing=side;};\n",
     "struct Ends {int left=0,right=0;static constexpr int wing=side;};\n"
     "// How far 16:9 moves a background layer (camera at $8200, $8280 or $8300; 0: none), for the sprites that go with it\n"
     "inline int (*layerOffset)(cps2recomp::M68K&,uint32_t layer,uint32_t actor)=nullptr;\n"),
    ("RightEnd, CameraBegin};", "RightEnd, CameraBegin, SubtractRight, LeftEdge, AddOutward, PlaceOutward, CompareScreen, SubtractLayer, ScreenActor, CompareCamera};"),
    ("    switch(site.op){\n    case Op::CameraBegin:break;\n", """    // Position relative to the camera: one that falls on the 4:3 edge or beyond moves to the new edge.
    const auto outward=[&](uint32_t offset){const int at=int16_t(offset);return at<=0x10?-ends.wing:at>=0x170?ends.wing:0;};
    switch(site.op){
    case Op::CameraBegin:break;
    case Op::SubtractRight:value=c.Sub(d,uint16_t(R16(c,c.a[3]+site.operand)+ends.wing),1,false,false);break;
    case Op::LeftEdge:value=uint16_t(R16(c,c.a[3]+site.operand)-ends.wing);c.Logic(value,1);break;
    case Op::AddOutward:value=c.Add(d,uint16_t(R16(c,c.a[3]+site.operand)+outward(d)),1,false,false);break;
    case Op::SubtractLayer:{                                             // a0: camera of the layer, a6: the sprite's actor
        const int move=layerOffset?layerOffset(c,c.a[0]&0xffffffu,c.a[6]&0xffffffu):0;
        value=c.Sub(d,uint16_t(R16(c,c.a[0]+site.operand)-move),1,false,false);break;
    }
    case Op::ScreenActor:                                                // a sprite placed on the screen, without a layer
        value=uint16_t(R16(c,c.a[6]+site.operand)+(layerOffset?layerOffset(c,0,c.a[6]&0xffffffu):0));c.Logic(value,1);break;
    case Op::CompareCamera:                                              // cmpi.w #x,$292(a5): 6 bytes
        c.Sub(c.bus.Read16(c.a[5]+0x292),widthOperand,1,false,false,false);
        c.cycles+=16+4*c.busWait;c.pc=site.pc+6;return true;
    case Op::CompareScreen:c.Sub(uint16_t(d)&0x8000?0:d,widthOperand,1,false,false,false);value=d;break;   // beyond the left edge: below any limit
    case Op::PlaceOutward:{
        const auto sum=uint16_t(R16(c,c.a[6]+site.operand)+d+outward(d));
        c.bus.Write16(c.a[6]+site.operand,sum);c.Logic(sum,1);
        c.cycles+=site.cycles+2*c.busWait;c.pc=site.pc+4;return true;
    }
"""),
]


def travel(text, fail):
    """wide_rules.h with the Hyper MAX limits and the operations of edge_sites.py."""
    for old, new in EDGE_OPS:
        if text.count(old) != 1:
            fail("the repo's wide_rules.h changed; cannot apply: " + old.strip().splitlines()[0])
        text = text.replace(old, new)
    if text.count("inline Ends battleTravel(") != 1 or not text.rstrip().endswith("}"):
        fail("the repo's wide_rules.h changed; cannot apply the stage limits")
    return text.rstrip()[:-1] + TRAVEL


VIDEO = [
    ('#include "video.h"', '#include "../video/video.h"'),
    ('#include "panel_pens.h"', '#include "../video/panel_pens.h"'),
    # Enlarged plate (Akuma's cave, windmills, Dhalsim, T. Hawk): the repeated rows and columns stay attached to the
    # drawing. Before, they were fixed to the screen and, when jumping, looked like interlaced lines.
    ("""    const int sourceLine = resample
        ? kFirstLine + ((rasterLine - kFirstLine) * sourceWidth + wide.plateBottom * (width - sourceWidth)) / width
        : rasterLine;
    const uint32_t y = (sourceLine + scrollY) & mapMask;
""",
     """    int sourceLine = rasterLine;
    if (resample) {
        const int64_t top = (kFirstLine + scrollY) & mapMask;
        const int64_t from = (top * width + wide.plateBottom * (width - sourceWidth) + sourceWidth - 1) / sourceWidth;
        sourceLine = static_cast<int>((rasterLine - kFirstLine + from) * sourceWidth / width - static_cast<int64_t>(scrollY & mapMask));
    }
    const uint32_t y = (sourceLine + scrollY) & mapMask;
"""),
    ("""    int out = -static_cast<int>(firstX & (size - 1)); // where the first (partly hidden) tile starts
    uint32_t column = firstX >> shift;
    for (; out < sourceWidth; out += size, column = (column + 1) & 63) {
""",
     """    int out = -static_cast<int>(firstX & (size - 1)); // where the first (partly hidden) tile starts
    uint32_t column = firstX >> shift;
    const int phase = resample ? static_cast<int>((static_cast<int64_t>(firstX) * width + sourceWidth - 1) / sourceWidth * sourceWidth -
                                                  static_cast<int64_t>(firstX) * width) : 0;
    for (; out < sourceWidth + (resample ? 1 : 0); out += size, column = (column + 1) & 63) {
"""),
    ("""            if (sample < 0 || sample >= sourceWidth) {
                continue;
            }
""",
     """            if (sample < 0 || sample >= sourceWidth + (resample ? 1 : 0)) {
                continue;
            }
"""),
    ("""                const int first = resample ? (sample * width + sourceWidth - 1) / sourceWidth : sample;
                const int last = resample ? ((sample + 1) * width + sourceWidth - 1) / sourceWidth : sample + 1;
""",
     """                const int first = resample ? std::max(0, (sample * width - phase + sourceWidth - 1) / sourceWidth) : sample;
                const int last = resample ? std::min(width, ((sample + 1) * width - phase + sourceWidth - 1) / sourceWidth) : sample + 1;
"""),
    # the ribbon (KNOCK OUT...) leaves undrawn the piece that touches the 4:3 edge when it matches it exactly
    ("for (int c = -1; start + c * 16 > -16; --c) extend(c);",
     "for (int c = 0; toLeft && start + c * 16 > -16; --c) extend(c);"),
    ("for (int c = kWidth / 16 + 1; start + c * 16 < width; ++c) extend(c);",
     "for (int c = kWidth / 16 + 1; toRight && start + c * 16 < width; ++c) extend(c);"),
    # and the two FIGHT lines slide out, one to each side: only the end that still touches the edge goes on
    ("""                    const int start = sourceLeft + (sx - sourceLeft) % 16;
""",
     """                    const int start = sourceLeft + (sx - sourceLeft) % 16;
                    const bool slides = tile >= 0x6960b && tile <= 0x6960d;
                    const bool toLeft = !slides || sx < sourceLeft + 32, toRight = !slides || sx >= width - wide.side - 16;
                    if (!toLeft && !toRight) continue;
"""),
    ("""                    continuedRibbons |= ribbonBit;
""",
     """                    if (!slides) continuedRibbons |= ribbonBit;
"""),
    ("""                        drawTile(tile, sx + cell * direction);
""",
     """                        const uint32_t next = hypersfaEdgeTile ? hypersfaEdgeTile(tile, cell * (direction / 16)) : tile;
                        if (next) drawTile(next, sx + cell * direction);
"""),
    # Pictures of the endings: the added columns are the picture's own, mirrored, under the actors
    ("""    if (kWide && wide.fillHoles && wide.side > 0) {
""",
     """    if (kWide && hypersfaMirrorSides && wide.side > 0) {
        for (int x = 0; x < hypersfaMirrorLeft; ++x) {
            pens[x] = pens[2 * hypersfaMirrorLeft - 1 - x];
            priority[x] = priority[2 * hypersfaMirrorLeft - 1 - x];
        }
        for (int x = hypersfaMirrorRight; x < width; ++x) {
            pens[x] = pens[2 * hypersfaMirrorRight - 1 - x];
            priority[x] = priority[2 * hypersfaMirrorRight - 1 - x];
        }
        if (hypersfaDarkSides && rasterLine < kFirstLine + 128) {
            for (int x = 0; x < hypersfaMirrorLeft - 8; ++x) pens[x] = pens[width - 1 - x] = 0xFFFF;
        }
    }
    if (kWide && wide.fillHoles && wide.side > 0) {
"""),
    ("""            const auto drawTile = [&](uint32_t tile, int sx) {
""",
     """            const auto drawTile = [&](uint32_t tile, int sx, bool turned = false) {
"""),
    ("""                    const uint8_t pen = pixels[flipX ? 15 - k : k];
                    if (sample < 0 || sample >= objectWidth""",
     """                    const uint8_t pen = pixels[flipX != turned ? 15 - k : k];
                    if (sample < 0 || sample >= objectWidth"""),
    ("""                drawTile(tile, sx);
""",
     """                drawTile(tile, sx);
                if (kWide && hypersfaMirrorObject && hypersfaMirrorObject(i / 4)) {
                    drawTile(tile, 2 * hypersfaMirrorLeft - 16 - sx, true);
                    drawTile(tile, 2 * hypersfaMirrorRight - 16 - sx, true);
                }
"""),
    ("""        for (int x = 0; x < width; ++x) out[x] = m_palette[pens[x]];
    }
    if (markFront) {
""",
     """        for (int x = 0; x < width; ++x) out[x] = pens[x] == 0xFFFF ? 0 : m_palette[pens[x]];   // 0xFFFF: hypersfaDarkSides
    }
    if (markFront) {
"""),
    # On the select screen the drawing showed one frame before its colors (when moving the cursor and, above all, on the "?" slots):
    # there the sprite list waits one frame.
    ("void Video::LatchObjects(const uint8_t *objectRam, const uint8_t *fromExtra) {\n",
     "bool hypersfaDelaySprites = false, hypersfaMirrorSides = false, hypersfaDarkSides = false;\n"
     "bool (*hypersfaMirrorObject)(int) = nullptr;\n"
     "int hypersfaMirrorLeft = 64, hypersfaMirrorRight = 448, hypersfaPictureLines = 0;\n"
     "uint32_t (*hypersfaEdgeTile)(uint32_t tile, int cell) = nullptr;\n"
     "void Video::LatchObjects(const uint8_t *objectRam, const uint8_t *fromExtra) {\n"
     "    static uint8_t lists[2][0x2000], extras[2][sizeof(m_objectsFromExtra)];\n"
     "    static unsigned turn = 0;\n"
     "    turn ^= 1;\n"
     "    memcpy(lists[turn], objectRam, sizeof lists[0]);\n"
     "    if (fromExtra) memcpy(extras[turn], fromExtra, sizeof extras[0]);\n"
     "    if (hypersfaDelaySprites) {\n"
     "        objectRam = lists[turn ^ 1];\n"
     "        if (fromExtra) fromExtra = extras[turn ^ 1];\n"
     "    }\n"),
    # Charlie's plane sways 4 pixels over a picture of exactly the lines on screen: past its ends, its last line goes on
    ("    const uint32_t y = (sourceLine + scrollY) & mapMask;\n",
     "    uint32_t y = (sourceLine + scrollY) & mapMask;\n"
     "    if (hypersfaPictureLines && which == 1 && rasterLine - kFirstLine < hypersfaPictureLines) {\n"
     "        const int first = int((kFirstLine + scrollY + 8) & mapMask) & ~15, last = first + hypersfaPictureLines - 1;\n"
     "        const int from = int((kFirstLine + scrollY + 8) & mapMask) - 8 + rasterLine - kFirstLine;\n"
     "        y = uint32_t(from < first ? first : from > last ? last : from) & mapMask;\n"
     "    }\n"),
]


def video(text, fail):
    """video.cpp (CPS-2) with the fixes above."""
    for old, new in VIDEO:
        if text.count(old) != 1:
            fail("the repo's video.cpp changed; cannot apply: " + old.strip().splitlines()[0])
        text = text.replace(old, new)
    declared = "namespace cps2recomp {\n"
    if text.count(declared) != 1:
        fail("the repo's video.cpp changed: cannot find the namespace")
    return text.replace(declared, declared + "extern bool hypersfaDelaySprites, hypersfaMirrorSides, hypersfaDarkSides, (*hypersfaMirrorObject)(int);\nextern int hypersfaMirrorLeft, hypersfaMirrorRight, hypersfaPictureLines;\nextern uint32_t (*hypersfaEdgeTile)(uint32_t, int);\n")
