#pragma once
#include <windows.h>
#include <d3d11.h>
#include <fstream>
#include <cstring>
// Read only this process's render texture, before Present.
inline bool capture(ID3D11Device* device, ID3D11DeviceContext* ctx, IDXGISwapChain* chain) {
    ID3D11Texture2D *back=nullptr,*copy=nullptr;
    if(FAILED(chain->GetBuffer(0,IID_PPV_ARGS(&back))))return false;
    D3D11_TEXTURE2D_DESC desc;back->GetDesc(&desc);
    desc.BindFlags=desc.MiscFlags=0;desc.Usage=D3D11_USAGE_STAGING;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    if(FAILED(device->CreateTexture2D(&desc,nullptr,&copy))){back->Release();return false;}
    ctx->CopyResource(copy,back);back->Release();
    D3D11_MAPPED_SUBRESOURCE map;
    if(FAILED(ctx->Map(copy,0,D3D11_MAP_READ,0,&map))){copy->Release();return false;}
    BITMAPINFOHEADER header{};
    header.biSize=sizeof(header);header.biWidth=desc.Width;header.biHeight=-LONG(desc.Height);
    header.biPlanes=1;header.biBitCount=32;header.biSizeImage=desc.Width*desc.Height*4;
    BITMAPFILEHEADER file{};
    file.bfType=0x4D42; file.bfOffBits=sizeof(file)+sizeof(header);file.bfSize=file.bfOffBits+header.biSizeImage;
    std::ofstream out("preview.bmp",std::ios::binary);
    out.write((char*)&file,sizeof(file));out.write((char*)&header,sizeof(header));
    std::vector<char> row(desc.Width*4);
    for(unsigned i=0;i<desc.Height;i++){
        std::memcpy(row.data(),(char*)map.pData+map.RowPitch*i,row.size());
        for(size_t j=0;j<row.size();j+=4)std::swap(row[j],row[j+2]);
        out.write(row.data(),row.size());
    }
    ctx->Unmap(copy,0);copy->Release();
    return bool(out);
}
