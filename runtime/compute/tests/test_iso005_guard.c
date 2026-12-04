#include "iso005_guard.h"
#include <stdio.h>
#include <stdlib.h>
#define CHECK(x) do{if(!(x)){fprintf(stderr,"FAIL line %d: %s\n",__LINE__,#x);return EXIT_FAILURE;}}while(0)
int main(void){
 iso005_guard a={0},b={0};
 CHECK(!iso005_begin(&a,false,true,true,false,0)&&a.reason==ISO005_POLICY&&!a.request);
 a=(iso005_guard){0};CHECK(!iso005_begin(&a,true,true,false,false,0)&&a.reason==ISO005_PRECONDITION);
 a=(iso005_guard){0};CHECK(!iso005_begin(&a,true,true,true,true,0)&&a.reason==ISO005_GATE_EARLY);
 a=(iso005_guard){0};CHECK(iso005_begin(&a,true,true,true,false,UINT32_MAX-500u));
 CHECK(iso005_sample(&a,true,true,false,false,498u)&&a.state==ISO005_DWELL);
 CHECK(iso005_sample(&a,true,true,false,false,499u)&&a.state==ISO005_PREPARED);
 CHECK(iso005_request(&a,500u)&&a.request);
 CHECK(iso005_sample(&a,true,true,false,false,519u)&&a.state==ISO005_WAIT_GATE);
 CHECK(!iso005_sample(&a,true,true,true,false,520u)&&a.reason==ISO005_GATE_TIMEOUT&&!a.request);
 CHECK(!iso005_begin(&a,true,true,true,false,0));
 CHECK(iso005_begin(&b,true,true,true,false,0));
 CHECK(iso005_sample(&b,true,true,false,false,1000));
 CHECK(iso005_request(&b,1000)&&iso005_sample(&b,true,true,true,false,1001)&&b.state==ISO005_ACTIVE);
 CHECK(a.state==ISO005_FAULT&&b.state==ISO005_ACTIVE);
 CHECK(!iso005_sample(&b,true,false,false,false,1002)&&!b.request&&b.reason==ISO005_CONTROL_LOST);
 b=(iso005_guard){0};CHECK(iso005_begin(&b,true,true,true,false,0));
 CHECK(!iso005_sample(&b,true,true,false,true,1)&&b.reason==ISO005_CANCELLED);
 b=(iso005_guard){0};CHECK(iso005_begin(&b,true,true,true,false,0));
 CHECK(!iso005_request(&b,1)&&b.reason==ISO005_PROTOCOL);
 b=(iso005_guard){0};CHECK(iso005_begin(&b,true,true,true,false,0));iso005_stop(&b);
 CHECK(!b.request&&b.state==ISO005_STOPPED&&!iso005_begin(&b,true,true,true,false,0));
 b=(iso005_guard){.state=(enum iso005_state)99,.request=true};
 CHECK(!iso005_sample(&b,true,true,true,false,0)&&!b.request&&b.reason==ISO005_PROTOCOL);
 /* Exhaustive discrete state-input combinations, including independent tile faults. */
 for(unsigned mask=0;mask<16;mask++){
  b=(iso005_guard){.state=ISO005_ACTIVE,.request=true};
  bool fixture=(mask&1)!=0,pg=(mask&2)!=0,gate=(mask&4)!=0,cancel=(mask&8)!=0;
  CHECK(iso005_sample(&b,fixture,pg,gate,cancel,10)==(mask==7));
  CHECK(b.request==(mask==7));
 }
 puts("PASS ISO005 guard: cold/refused, dwell/wrap, premature gate, timeout, loss, cancel, stop, independent tile, exhaustive active inputs");
 return EXIT_SUCCESS;
}
