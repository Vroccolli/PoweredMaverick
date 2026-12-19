// Included inside Device. Both display pages keep the original HD texture.
ComPtr<ID3D11Texture2D> pages[2],compact,download;
ComPtr<ID3D11ShaderResourceView> pageView[2],depthView,stencilView;
ComPtr<ID3D11RenderTargetView> pageTarget[2],back;
ComPtr<ID3D11UnorderedAccessView> compactView;
ComPtr<ID3D11ComputeShader> resolve;
ComPtr<ID3D11VertexShader> displayVS;
ComPtr<ID3D11PixelShader> displayPS;
ComPtr<ID3D11Buffer> overlay;
ComPtr<IDXGISwapChain> chain;
bool retained[2]{},direct=true;
U windowW=0,windowH=0,presents=0;

void initDisplay(){
    auto c=compile("resolvePage","cs_5_0");
    ok(dev->CreateComputeShader(c->GetBufferPointer(),c->GetBufferSize(),nullptr,&resolve));
    auto v=compile("screenVertex","vs_5_0"),p=compile("screenPixel","ps_5_0");
    ok(dev->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&displayVS));
    ok(dev->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&displayPS));
    D3D11_BUFFER_DESC b{};b.ByteWidth=16;b.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
    ok(dev->CreateBuffer(&b,nullptr,&overlay));
    D3D11_TEXTURE2D_DESC t{};
    t.Width=512;t.Height=272;t.MipLevels=t.ArraySize=t.SampleDesc.Count=1;
    t.Format=DXGI_FORMAT_R32G32_UINT;t.BindFlags=D3D11_BIND_UNORDERED_ACCESS;
    ok(dev->CreateTexture2D(&t,nullptr,&compact));
    ok(dev->CreateUnorderedAccessView(compact.Get(),nullptr,&compactView));
    t.Usage=D3D11_USAGE_STAGING;t.BindFlags=0;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    ok(dev->CreateTexture2D(&t,nullptr,&download));
    direct=!getenv("POWEREDUP_LEGACY_DISPLAY");
}
void makePages(D3D11_TEXTURE2D_DESC t){
    t.Format=DXGI_FORMAT_R8G8B8A8_UNORM;t.BindFlags=D3D11_BIND_RENDER_TARGET|D3D11_BIND_SHADER_RESOURCE;
    for(int i=0;i<2;i++){
        retained[i]=false;
        ok(dev->CreateTexture2D(&t,nullptr,pages[i].ReleaseAndGetAddressOf()));
        ok(dev->CreateRenderTargetView(pages[i].Get(),nullptr,pageTarget[i].ReleaseAndGetAddressOf()));
        ok(dev->CreateShaderResourceView(pages[i].Get(),nullptr,pageView[i].ReleaseAndGetAddressOf()));
    }
    t.Format=DXGI_FORMAT_R24G8_TYPELESS;t.BindFlags=D3D11_BIND_DEPTH_STENCIL|D3D11_BIND_SHADER_RESOURCE;
    ok(dev->CreateTexture2D(&t,nullptr,depth.ReleaseAndGetAddressOf()));
    D3D11_SHADER_RESOURCE_VIEW_DESC d{};
    d.ViewDimension=D3D11_SRV_DIMENSION_TEXTURE2D;d.Texture2D.MipLevels=1;
    d.Format=DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
    ok(dev->CreateShaderResourceView(depth.Get(),&d,depthView.ReleaseAndGetAddressOf()));
    d.Format=DXGI_FORMAT_X24_TYPELESS_G8_UINT;
    ok(dev->CreateShaderResourceView(depth.Get(),&d,stencilView.ReleaseAndGetAddressOf()));
    readColor.Reset();
}
void snapshotPage(U page){
    ID3D11ShaderResourceView* inputs[]={pageView[page].Get(),depthView.Get(),stencilView.Get()};
    ctx->CSSetShader(resolve.Get(),nullptr,0);
    ctx->CSSetShaderResources(1,3,inputs);
    ctx->CSSetUnorderedAccessViews(0,1,compactView.GetAddressOf(),nullptr);
    ctx->Dispatch(32,34,1);
    ID3D11ShaderResourceView* empty[3]={};
    ID3D11UnorderedAccessView* clear=nullptr;
    ctx->CSSetShaderResources(1,3,empty);
    ctx->CSSetUnorderedAccessViews(0,1,&clear,nullptr);
    ctx->CopyResource(download.Get(),compact.Get());
}
void capture(U page,U* output,U pitch,bool bgra){
    if(!readColor){
        D3D11_TEXTURE2D_DESC t{};pages[page]->GetDesc(&t);
        t.Usage=D3D11_USAGE_STAGING;t.BindFlags=0;t.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
        ok(dev->CreateTexture2D(&t,nullptr,&readColor));
    }
    ctx->CopyResource(readColor.Get(),pages[page].Get());
    Read rgb(ctx.Get(),readColor.Get());
    for(U y=0;y<272*scale;y++){
        auto dst=output+y*pitch;auto src=rgb.row(y);
        if(!bgra) memcpy(dst,src,480*scale*4);
        else for(U x=0;x<480*scale;x++){
            U c=src[x];dst[x]=((c&255)<<16)|(c&0xff00)|((c>>16)&255);
        }
    }
}
void displayPage(HWND window,U page,U w,U h,float fps,bool show){
    if(!chain){
        ComPtr<IDXGIDevice> dx;ComPtr<IDXGIAdapter> adapter;ComPtr<IDXGIFactory> factory;
        ok(dev.As(&dx));ok(dx->GetAdapter(&adapter));ok(adapter->GetParent(IID_PPV_ARGS(&factory)));
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferDesc.Format=DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BufferDesc.Width=w;desc.BufferDesc.Height=h;desc.SampleDesc.Count=1;
        desc.BufferUsage=DXGI_USAGE_RENDER_TARGET_OUTPUT;desc.BufferCount=2;
        desc.OutputWindow=window;desc.Windowed=TRUE;desc.SwapEffect=DXGI_SWAP_EFFECT_DISCARD;
        ok(factory->CreateSwapChain(dev.Get(),&desc,&chain));
        factory->MakeWindowAssociation(window,DXGI_MWA_NO_ALT_ENTER);
        windowW=w;windowH=h;
    }
    if(w!=windowW || h!=windowH){
        back.Reset();
        ok(chain->ResizeBuffers(0,w,h,DXGI_FORMAT_UNKNOWN,0));windowW=w;windowH=h;
    }
    if(!back){
        ComPtr<ID3D11Texture2D> buffer;
        ok(chain->GetBuffer(0,IID_PPV_ARGS(&buffer)));
        ok(dev->CreateRenderTargetView(buffer.Get(),nullptr,&back));
    }
    U vw=std::min(w,h*480/272),vh=vw*272/480;
    if(!vw || !vh)return;
    U x=(w-vw)/2,y=(h-vh)/2;
    D3D11_VIEWPORT vp{float(x),float(y),float(vw),float(vh),0,1};
    D3D11_RECT rect{LONG(x),LONG(y),LONG(x+vw),LONG(y+vh)};
    U labels[4]={x+vw,y+vh,U(std::max(0.f,fps)*10+.5f),U(show && vw>=100 && vh>=36)};
    ctx->UpdateSubresource(overlay.Get(),0,nullptr,labels,0,0);
    ctx->RSSetViewports(1,&vp);ctx->RSSetScissorRects(1,&rect);
    ctx->OMSetDepthStencilState(nullptr,0);ctx->OMSetBlendState(nullptr,nullptr,~0u);
    ctx->OMSetRenderTargets(1,back.GetAddressOf(),nullptr);
    const float black[4]={0,0,0,1};
    if(vw!=w || vh!=h)ctx->ClearRenderTargetView(back.Get(),black);
    ctx->IASetInputLayout(nullptr);ctx->VSSetShader(displayVS.Get(),nullptr,0);
    ctx->PSSetShader(displayPS.Get(),nullptr,0);
    ctx->PSSetShaderResources(1,1,pageView[page].GetAddressOf());
    ctx->PSSetConstantBuffers(0,1,overlay.GetAddressOf());ctx->Draw(3,0);
    ID3D11ShaderResourceView* empty=nullptr;ctx->PSSetShaderResources(1,1,&empty);
    ctx->OMSetRenderTargets(0,nullptr,nullptr);
    ctx->IASetInputLayout(layout.Get());ctx->VSSetShader(vs.Get(),nullptr,0);ctx->PSSetShader(ps.Get(),nullptr,0);
    vp={0,0,float(512*scale),float(272*scale),0,1};ctx->RSSetViewports(1,&vp);
    ok(chain->Present(0,0));
    if(++presents==1 || presents%500==0)fprintf(stderr,"GPU direct display %u\n",presents);
}
