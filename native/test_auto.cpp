#include "auto_scale.hpp"
#include <cassert>
#include <cstdio>

int main(int argc,char **argv){
    AutoScale autoScale;
    autoScale.enabled=true;
    auto now=AutoScale::Clock::now();
    for(int i=0;i<64;i++){
        now+=std::chrono::milliseconds(i==30?96:17);
        assert(autoScale.next(3,true,now)==3);
    }
    for(int i=0;i<64;i++){
        now+=std::chrono::milliseconds(46);
        assert(autoScale.next(3,false,now)==3);
    }
    autoScale.enabled=false;
    for(int i=0;i<64;i++){
        now+=std::chrono::milliseconds(60);
        assert(autoScale.next(4,true,now)==4);
    }
    if(argc==3){
        auto timing=fopen(argv[1],"r"),size=fopen(argv[2],"r");
        assert(timing && size);
        int tick,id,w,h;
        long long time,end;
        unsigned address;
        autoScale.enabled=true;
        while(fscanf(timing,"%d,%lld,%lld,%u",&tick,&time,&end,&address)==4){
            assert(fscanf(size,"%d,%d,%d",&id,&w,&h)==3 && tick==id);
            if(autoScale.next(3,w>480,AutoScale::Clock::time_point{}+std::chrono::microseconds(time))==2){
                printf("3x to 2x at update %d\n",tick);
                return 0;
            }
        }
        return 1;
    }
}
