#pragma once
// ABI v1. All page indices are zero-based. Buffers belong to the caller.
struct PdfApi {
 void* (*open)(const wchar_t*,const wchar_t*);
 void (*close)(void*);
 int (*pages)(void*);
 int (*angle)(void*,int);
 bool (*size)(void*,int,double*,double*);
 bool (*pixels)(void*,int,int,int,unsigned char*);
 bool (*append)(void*,const char*,int);
 bool (*extract)(void*,const int*,int,const wchar_t*);
 bool (*rotate)(void*,const int*,int,int,const wchar_t*);
 bool (*password)(void*,const wchar_t*,const wchar_t*);
};