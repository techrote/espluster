#include "interlock005b.h"
#include <stdio.h>
#include <stdlib.h>
#define C(x) do{if(!(x)){fprintf(stderr,"FAIL %d %s\n",__LINE__,#x);return EXIT_FAILURE;}}while(0)
int main(void){
 b05_inputs idle={.fixture=true,.pg=true},live=idle;live.gate=live.window=live.cycle=true;
 b05_inputs done=live;done.done=true;done.gate=false;
 b05_guard g={0},other={0};
 C(!b05_begin(&g,false,idle,0)&&g.reason==B05_POLICY);
 g=(b05_guard){0};C(b05_begin(&g,true,idle,UINT32_MAX-500u));
 C(b05_dwell(&g,idle,498u)&&g.state==B05_DWELL);
 C(b05_dwell(&g,idle,499u)&&g.state==B05_READY);
 C(b05_ticket(&g,idle,500u)&&g.state==B05_WAIT);
 C(b05_wait(&g,live,501u)&&g.state==B05_ACTIVE);
 C(b05_complete(&g,done)&&g.completed==1);
 C(!b05_ticket(&g,live,502u)&&g.state==B05_FAULT&&!g.request);
 C(!b05_begin(&g,true,idle,503u));
 C(b05_begin(&other,true,idle,0)&&b05_dwell(&other,idle,1000));
 C(b05_ticket(&other,idle,1001)&&!b05_wait(&other,idle,1031)&&other.reason==B05_TIMEOUT);
 for(unsigned mask=0;mask<512;mask++){
   b05_inputs s={.fixture=(mask&1)!=0,.pg=(mask&2)!=0,.gate=(mask&4)!=0,
     .cycle=(mask&8)!=0,.window=(mask&16)!=0,.fault=(mask&32)!=0,
     .selected=(mask&64)!=0,.abort=(mask&128)!=0,.done=(mask&256)!=0};
   g=(b05_guard){.state=B05_ACTIVE,.request=true};
   C(b05_complete(&g,s)==(mask==283));
   C(g.request==(mask==283));
   if(mask!=283)C(g.completed==0&&g.state==B05_FAULT);
 }
 g=(b05_guard){.state=B05_READY,.request=true};b05_stop(&g);C(!g.request&&g.state==B05_STOPPED);
 puts("PASS interlock005b digital completion, stuck/absent window, 512 fault input combinations, no rearm and wrap");
 return EXIT_SUCCESS;
}
