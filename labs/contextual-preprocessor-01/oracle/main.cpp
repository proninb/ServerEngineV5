#define CAT0(a,b) a##b
#define CAT(a,b) CAT0(a,b)
#define STR0(x) #x
#define STR(x) STR0(x)
#define F(x) x+x
#define N 7
#define V(a,...) a , __VA_ARGS__
#define T int
#include "ctx.h"
#undef T
#define T double
#include "ctx.h"
#include "once.h"
#include "once.h"
#if defined(N) && N*2==14 && (1 || 1/0)
int CAT(v,N)=F(F(1));
const char* name = STR(CAT(v,N));
const char* text = STR0(foo  + bar);
int v[] = {V(1,2,3)};
#endif
