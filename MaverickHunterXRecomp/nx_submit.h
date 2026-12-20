/* Record one ordered game list and present directly to the handheld swapchain. */
static void hd_capture(unsigned frame) {
    char path[128];
    snprintf(path,sizeof path,NX_ROOT "/hd-%04u.bmp",frame);
    FILE *f=fopen(path,"wb");
    require(f!=NULL,"HD capture file");
    const uint16_t magic=0x4d42;
    const uint32_t header[]={54+HD_W*HD_H*4,0,54,40,HD_W,(uint32_t)-HD_H,0x200001,0,0,0,0,0,0};
    fwrite(&magic,2,1,f);
    fwrite(header,sizeof header,1,f);
    const unsigned *src=dkMemBlockGetCpuAddr(gpu.mem[8]);
    for(unsigned y=0;y<HD_H;y++) {
        unsigned row[HD_W];
        for(unsigned x=0;x<HD_W;x++) {
            unsigned c=src[y*HD_W+x];
            row[x]=0xff000000|((c&255)<<16)|(c&0xff00)|((c>>16)&255);
        }
        require(fwrite(row,4,HD_W,f)==HD_W,"HD capture write");
    }
    fclose(f);
}
static int movie_active;
static void hd_submit(unsigned frame) {
    unsigned game_vertices=gpu.count,game_runs=gpu.nruns;
    if(!movie_active) picker_overlay();
    fps_overlay();
    uint64_t begin=armGetSystemTick();
    int page=dkQueueAcquireImage(gpu.queue,gpu.swap);
    uint64_t acquired=armGetSystemTick();
    require(page>=0 && page<2,"deko3d swapchain acquire");
    DkCmdBuf cmd=gpu.cmd[gpu.slot];
    dkCmdBufClear(cmd);
    dkCmdBufAddMemory(cmd,gpu.mem[5+4*gpu.slot],0,HD_CMD);
    dkCmdBufBarrier(cmd,DkBarrier_Primitives,DkInvalidateFlags_Shader|DkInvalidateFlags_Image);
    dkCmdBufBindRenderTarget(cmd,&gpu.view[page],&gpu.view[2]);
    DkViewport vp={5,0,1270,720,0,1};
    DkScissor sc={0,0,1280,720};
    dkCmdBufSetViewports(cmd,0,&vp,1);
    dkCmdBufSetScissors(cmd,0,&sc,1);
    DkRasterizerState rs; dkRasterizerStateDefaults(&rs); rs.cullMode=DkFace_None;
    dkCmdBufBindRasterizerState(cmd,&rs);
    DkColorWriteState cw; dkColorWriteStateDefaults(&cw);
    dkCmdBufBindColorWriteState(cmd,&cw);
    dkCmdBufClearColorFloat(cmd,0,DkColorMask_RGBA,0,0,0,1);
    dkCmdBufClearDepthStencil(cmd,true,gpu.clearZ/65535.f,255,0);
    sc.x=5; sc.width=1270;
    dkCmdBufSetScissors(cmd,0,&sc,1);
    unsigned bound=0;
    dkCmdBufBindStorageBuffer(cmd,DkStage_Vertex,0,dkMemBlockGetGpuAddr(gpu.mem[6+4*gpu.slot]),HD_VERTS*sizeof(HdVertex));
    dkCmdBufBindStorageBuffer(cmd,DkStage_Vertex,1,dkMemBlockGetGpuAddr(gpu.mem[7+4*gpu.slot]),HD_DATA);
    dkCmdBufBindStorageBuffer(cmd,DkStage_Fragment,0,dkMemBlockGetGpuAddr(gpu.mem[7+4*gpu.slot]),HD_DATA+SELECT_BYTES);
    for(unsigned i=0;i<gpu.nruns;i++){
        unsigned end=i+1<gpu.nruns?gpu.runs[i+1].first:gpu.count;
        unsigned start=gpu.runs[i].first;
        if(start==end) continue;
        // Keep the original ordering of model, background and overlay draws.
        unsigned shader=1+gpu.runs[i].state.fast;
        if(shader!=bound) {
            const DkShader *shaders[]={&gpu.shaders[0],&gpu.shaders[shader]};
            dkCmdBufBindShaders(cmd,DkStageFlag_GraphicsMask,shaders,2);
            bound=shader;
        }
        hd_state(cmd,gpu.runs[i].state);
        dkCmdBufDraw(cmd,DkPrimitive_Triangles,end-start,1,start,0);
    }
    int capture=self_test && (picker_test==4 ? (frame==1450 || frame==2550 || frame==2850 || frame==3150 || frame==3420) : picker_test==3 ? (frame==1100 || frame==1260 || frame==1400 || frame==1550 || frame==1850) : picker_test ? (frame==605 || frame==1515 || frame==630 || frame==1100 || frame==1450 || frame==1480 || frame==1740) : frame==420 || frame==600 || frame==990 || frame==1350 || frame==1510 || frame==1740 || frame==1920 || frame==2040 || frame==2160 || frame==2520);
    dkCmdBufBarrier(cmd,DkBarrier_Primitives,0);
    if(capture) {
        DkImageRect rect={0,0,0,HD_W,HD_H,1};
        DkCopyBuf dst={dkMemBlockGetGpuAddr(gpu.mem[8]),0,0};
        dkCmdBufCopyImageToBuffer(cmd,&gpu.view[page],&rect,&dst,0);
    }
    dkQueueSubmitCommands(gpu.queue,dkCmdBufFinishList(cmd));
    dkQueueSignalFence(gpu.queue,&gpu.fence[gpu.slot],true);
    gpu.pending[gpu.slot]=1;
    uint64_t submitted=armGetSystemTick();
    dkQueuePresentImage(gpu.queue,gpu.swap,page);
    uint64_t shown=armGetSystemTick();
    if(capture) dkQueueWaitIdle(gpu.queue);
    // Let the GPU draw while the game prepares the next list.
    gpu.slot^=1;
    if(gpu.pending[gpu.slot])
        require(dkFenceWait(&gpu.fence[gpu.slot],-1)==DkResult_Success,"deko3d frame fence");
    gpu.verts=dkMemBlockGetCpuAddr(gpu.mem[6+4*gpu.slot]);
    gpu.data=dkMemBlockGetCpuAddr(gpu.mem[7+4*gpu.slot]);
    require(!dkQueueIsInErrorState(gpu.queue),"deko3d submit");
    uint64_t end=armGetSystemTick();
    timing[presented&65535]=(FrameTiming){presented+1,game_vertices/3,game_runs,(gpu.used+gpu.select_decoded)/256,
        blank_count-last_blank,prior_end?begin-prior_end:0,acquired-begin,submitted-acquired,
        shown-submitted,end-shown,gpu.select_fast,gpu.select_hits,gpu.select_decoded,gpu.skipped,gpu.fx_triangles};
    prior_end=end;
    last_blank=blank_count;
    fps_sample(++presented);
    if(!movie_active) audio_tick();
    if(self_test && picker_test==4 && frame>=2520 && frame%15==0)
        fprintf(stderr,"Vile %u scene %u character %u slots %u %u %u energy %.2f\n", frame,
            psp_read8(0x22eeb0),psp_read8(0x223851),psp_read8(0x223837),psp_read8(0x223838),
            psp_read8(0x223839),psp_read_f32(0x22e9a0+0x32c));
    if(capture) hd_capture(frame);
    if(presented==1 || presented%600==0 || capture)
        fprintf(stderr,"%u presents, list %u, %u triangles, %u runs, %u.%u FPS, %llu ms, faults %llu\n",
            presented,frame,game_vertices/3,game_runs,fps_tenths/10,fps_tenths%10,(unsigned long long)GetTickCount64(),
            (unsigned long long)psp_mem_bad_access);
}
