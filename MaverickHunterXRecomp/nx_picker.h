/* Powered Up's pixel font and selection colors, drawn in the 720p pass. */
static void picker_text(int x,int y,const char *s,int scale,unsigned color) {
        static const unsigned char font[][7]={
          {14,17,17,31,17,17,17},{30,17,17,30,17,17,30},{15,16,16,16,16,16,15},
          {30,17,17,17,17,17,30},{31,16,16,30,16,16,31},{31,16,16,30,16,16,16},
          {15,16,16,19,17,17,15},{17,17,17,31,17,17,17},{31,4,4,4,4,4,31},
          {7,2,2,2,2,18,12},{17,18,20,24,20,18,17},{16,16,16,16,16,16,31},
          {17,27,21,21,17,17,17},{17,25,25,21,19,19,17},{14,17,17,17,17,17,14},
          {30,17,17,30,16,16,16},{14,17,17,17,21,18,13},{30,17,17,30,20,18,17},
          {15,16,16,14,1,1,30},{31,4,4,4,4,4,4},{17,17,17,17,17,17,14},
          {17,17,17,17,17,10,4},{17,17,17,21,21,21,10},{17,17,10,4,10,17,17},
          {17,17,10,4,4,4,4},{31,1,2,4,8,16,31},
          {14,17,19,21,25,17,14},{4,12,4,4,4,4,14},{14,17,1,2,4,8,31},
          {30,1,1,14,1,1,30},{2,6,10,18,31,2,2},{31,16,16,30,1,1,30},
          {14,16,16,30,17,17,14},{31,1,2,4,8,8,8},{14,17,17,14,17,17,14},
          {14,17,17,15,1,1,14},{14,17,1,2,4,0,4}
        };
        for(;*s;++s,x+=6*scale){
            if(*s==' ')continue;
            int k=*s=='?'?36:*s>='A'&&*s<='Z'?*s-'A':*s>='0'&&*s<='9'?26+*s-'0':-1;
            if(k<0)continue;
            for(int j=0;j<7;j++)for(int i=0;i<5;i++)
                if(font[k][j]&(16>>i))fps_rect(x+i*scale,y+j*scale,scale,scale,color);
        }
    }

static const char *picker_character(int i) {
    return picker.character[i]==0?"X":picker.character[i]==1?"VILE":"UNKNOWN";
}
static const char *picker_difficulty(int i) {
    return picker.difficulty[i]==0?"NORMAL":picker.difficulty[i]==1?"HARD":"UNKNOWN";
}
static void picker_overlay(void) {
    if(!picker.mode) return;
    unsigned mat[10]={0,1};
    require(gpu.nruns<8192 && gpu.count+42000<HD_VERTS,"save picker capacity");
    gpu.material=hd_copy(mat,sizeof mat);
    gpu.runs[gpu.nruns++]=(HdRun){{.blend=0x1000032},gpu.count};
    const unsigned ink=0xff391607,white=0xfffffaf3,aqua=0xffffde62,gold=0xff5ce4ff;
    int page=picker.index/PICKER_ROWS,first=page*PICKER_ROWS;
    fps_rect(0,0,1280,720,ink);
    for(int y=0;y<720;y+=12) fps_rect(0,y,1280,2,0xff461f0d);
    fps_rect(158,45,980,646,0xff210f04);
    fps_rect(150,37,980,646,aqua);
    fps_rect(156,43,968,634,0xff602913);
    picker_text(201,57,picker.mode==5?"SAVE CAMPAIGN":"LOAD CAMPAIGN",6,white);
    char label[40];
    snprintf(label,sizeof label,"PAGE %d OF %d",page+1,(picker.count+PICKER_ROWS-1)/PICKER_ROWS);
    picker_text(870,70,label,3,aqua);
    picker_text(236,115,"SLOT",3,aqua);
    picker_text(548,115,"CHARACTER",3,aqua);
    picker_text(840,115,"DIFFICULTY",3,aqua);
    for(int row=0;row<PICKER_ROWS;row++) {
        int i=first+row,y=144+row*56;
        if(i>=picker.count) break;
        int selected=i==picker.index;
        fps_rect(200,y,880,49,selected?gold:0xff86401d);
        fps_rect(200,y,9,49,selected?white:aqua);
        snprintf(label,sizeof label,"%02d",picker.ids[i]+1);
        picker_text(236,y+10,label,4,selected?ink:white);
        int status=picker.status[i];
        if(status==1 && !(selected && picker.error)) {
            picker_text(548,y+10,picker_character(i),4,selected?ink:white);
            picker_text(840,y+10,picker_difficulty(i),4,selected?ink:white);
        } else {
            picker_text(548,y+14,selected&&picker.error?"FILE ERROR":
                status<0?"UNAVAILABLE":"EMPTY",3,selected?ink:aqua);
        }
    }
    picker_text(200,622,"UP DOWN  MOVE",3,aqua);
    picker_text(482,622,"L R  PAGE",3,aqua);
    picker_text(724,622,"A  SELECT",3,white);
    picker_text(954,622,"B  BACK",3,white);
    if(picker.confirm) {
        fps_rect(0,0,1280,720,0x990c0601);
        fps_rect(264,245,768,246,0xff210f04);
        fps_rect(256,237,768,246,gold);
        fps_rect(262,243,756,234,ink);
        snprintf(label,sizeof label,"REPLACE SLOT %02d?",picker.ids[picker.index]+1);
        picker_text(355,275,label,6,gold);
        snprintf(label,sizeof label,"%s   %s",picker_character(picker.index),picker_difficulty(picker.index));
        picker_text(640-12*(int)strlen(label),339,label,4,white);
        picker_text(354,407,"A  REPLACE",4,white);
        picker_text(746,407,"B  BACK",4,aqua);
    }
}
