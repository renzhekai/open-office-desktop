#include "pdf_api.h"
#include <windows.h>
#include <memory>
#include <fstream>
#include <PdfFile/PdfFile.h>

namespace {
struct Fonts {
 NSFonts::IApplicationFonts* ptr=NSFonts::NSApplication::Create();
 Fonts(){ptr->Initialize();}
 ~Fonts(){ptr->Release();}
};
CPdfFile& pdf(void* p){return *static_cast<CPdfFile*>(p);}
void* load(const wchar_t* path,const wchar_t* password){
 static Fonts fonts;
 auto f=std::make_unique<CPdfFile>(fonts.ptr);
 if(!f->LoadFromFile(path,L"",password,password)||f->GetError()||f->GetPagesCount()<=0)return nullptr;
 return f.release();
}
bool extract(void* p,const int* pages,int count,const wchar_t* dest){
 std::unique_ptr<BYTE[]> data(pdf(p).SplitPages(pages,count));
 if(!data)return false;
 int len=0;
 memcpy(&len,data.get(),4);
 if(len<=4)return false;
 std::ofstream out(dest,std::ios::binary);
 out.write(reinterpret_cast<char*>(data.get()+4),len-4);
 out.close();
 return out.good();
}
bool rotate(void* p,const int* pages,int count,int angle,const wchar_t* dest){
 auto& f=pdf(p);
 std::vector<int> angles; for(int i=0;i<count;++i) angles.push_back(f.GetRotate(pages[i]));
 if(!f.EditPdf(dest))return false;
 for(int i=0;i<count;++i){
 int a=(angles[i]+angle)%360;
 if(!f.EditPage(pages[i]))return false;
 f.RotatePage(a);
 }
 f.Close();
 return true;
}
const PdfApi api{
 load,[](void* p){delete &pdf(p);},
 [](void* p){return pdf(p).GetPagesCount();},
 [](void* p,int i){return pdf(p).GetRotate(i);},
 [](void* p,int i,double* w,double* h){double x,y; pdf(p).GetPageInfo(i,w,h,&x,&y);return *w>0&&*h>0;},
 [](void* p,int i,int w,int h,unsigned char* dst){
 std::unique_ptr<BYTE[]> rgba(pdf(p).ConvertToPixels(i,w,h,true));
 if(!rgba)return false;
 memcpy(dst,rgba.get(),size_t(w)*h*4);
 return true;},
 [](void* p,const char* data,int n){
 auto* buf=static_cast<BYTE*>(malloc(n));
 if(!buf)return false;
 memcpy(buf,data,n);
 return pdf(p).MergePages(buf,n);},
 extract,rotate,
 [](void* p,const wchar_t* dest,const wchar_t* pw){return pdf(p).ChangePassword(dest,pw)==0;}
};
}
extern "C" __declspec(dllexport) const PdfApi* openoffice_pdf_v1(){return &api;}