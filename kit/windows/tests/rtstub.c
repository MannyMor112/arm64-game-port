int _fltused=1;
void *memset(void*a,int b,unsigned c){unsigned char*q=a;while(c--)*q++=(unsigned char)b;return a;}
