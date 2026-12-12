// Host-only renderer harness. -fno-access-control matches the retained Roofed
// Lab fixture convention; no production source, save data or navigation changes.
#include "shared/workloads.hpp"
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <map>
using namespace rooflab;
using Clock=std::chrono::steady_clock;
static const char* name(){return Cavern::CrystalRun?"crystal-run":Cavern::LongForest?"longwood":"roofed-atlas";}
static void bytes(const std::filesystem::path& p,const uint8_t *v,size_t n){std::ofstream f(p,std::ios::binary);f.write(reinterpret_cast<const char*>(v),std::streamsize(n));require(f.good(),"output write failed");}
static float smooth(float t){return t*t*(3-2*t);}
static Cavern::Pose camera(const Cavern::Pose& origin,const std::string& motion,float t){
 auto p=origin;const float q=smooth(t),derivative=6*t*(1-t);
 if(motion=="forward"||motion=="corridor"||motion=="complex")p.x+=float(Cavern::CrystalRun?8:Cavern::LongForest?6:1.5)*q;
 else if(motion=="curve"){
  const float travel=Cavern::CrystalRun?6.f:Cavern::LongForest?3.f:1.5f;
  p.x+=travel*q;p.z+=.35f*std::sin(Pi*q);
  p.heading=std::atan2(travel,.35f*Pi*std::cos(Pi*q));
  (void)derivative;
 }else if(motion=="rotate90")p.heading+=Pi*.5f*q;
 else if(motion=="rotate180")p.heading+=Pi*q;
 else if(motion=="rotate360")p.heading+=Pi*2*q;
 else if(motion=="pitch")p.pitch=-.5f+q;
 else if(motion=="near-wall"){p.x+=.12f*std::sin(Pi*2*t);p.heading+=.35f*std::sin(Pi*t);}
 else if(motion=="stacked"){p.heading+=Pi*.65f*q;p.pitch=-.20f+.50f*std::sin(Pi*t);}
 else if(motion=="lighting"){p.heading+=Pi*q;p.pitch=.3f*std::sin(Pi*2*t);}
 else throw std::runtime_error("unknown motion");
 p.speed=0;return p;
}
int main(int argc,char** argv){try{
 if(argc!=5&&argc!=7)throw std::runtime_error("usage: capture_corpus MOTION SECONDS FPS OUTPUT_DIR [FRAME_START FRAME_STEP]");
 const std::string motion=argv[1];const unsigned seconds=unsigned(std::stoul(argv[2])),fps=unsigned(std::stoul(argv[3]));
 require((seconds==1||seconds==2||seconds==3||seconds==5)&&(fps==20||fps==30||fps==60),"unsupported finite corpus size");
 const unsigned frame_start=argc==7?unsigned(std::stoul(argv[5])):0,frame_step=argc==7?unsigned(std::stoul(argv[6])):1;
 require(frame_step>=1&&frame_step<=512&&frame_start<seconds*fps,"invalid frame partition");
 const std::filesystem::path out=argv[4];std::filesystem::create_directories(out);
 Session s;Case c;c.range=Cavern::CrystalRun?64:Cavern::LongForest?64:48;c.geometry=Cavern::CrystalRun?3:0;c.hud=false;
 if(Cavern::CrystalRun&&motion=="complex")c.view=1;
 if(Cavern::CrystalRun&&(motion=="lighting"||motion=="rotate360"))c.view=6;
 if(Cavern::LongForest&&motion=="lighting")c.view=4;
 if(motion=="stacked"){c.fixture=true;c.fixtureView=0;}
 if(!Cavern::NightForest&&motion=="near-wall")c.view=1;
 configure(s,c);const auto origin=s.game().pose();const auto scene=sceneHash(s.game());
 std::array<uint16_t,320*240> pixels{};std::array<uint8_t,320*240*2> wire{};std::array<uint8_t,320*240> indices{};std::array<uint8_t,512> palette{};
 std::map<uint16_t,uint8_t> colors;
 for(unsigned i=0;i<256;i++){uint16_t v=s.game_.palette_[i];palette[2*i]=uint8_t(v>>8);palette[2*i+1]=uint8_t(v);if(!colors.count(v))colors[v]=uint8_t(i);}
 bytes(out/"palette.rgb565",palette.data(),palette.size());
 std::ofstream metadata(out/"frames.csv");metadata<<"frame,timestamp_us,render_us,x,feet,z,heading,pitch,scene_hash,simulation_hash,dda_steps,native_samples,body_clear\n";
 metadata<<std::setprecision(9);const unsigned count=seconds*fps;
 for(unsigned i=frame_start;i<count;i+=frame_step){
  const float t=float(i)/float(count);const auto pose=camera(origin,motion,t);
  require(std::isfinite(pose.heading)&&std::isfinite(pose.pitch),"invalid fixture camera");
  s.game_.state_=s.game_.previous_=pose;
  const auto before=s.game().stateHash();const auto t0=Clock::now();Cavern::Projection projection;
  require(s.beginBandedFrame(projection,1,nullptr,nullptr,false,nullptr,true,true,4,Cavern::SurfaceReworked,-1,Cavern::Raster::Native),"projection rejected");
  require(projection.width_==320&&projection.height_==240&&projection.repeat_==1,"reference is not native resolution");
  for(unsigned y=0;y<240;y+=8){
   require(s.projectDisplayRowsThrough(int(y+8)),"missing projected strip");
   require(projection.readyRows()==y+8&&projection.readyDisplayRow(y)&&projection.readyDisplayRow(y+7),"strip ownership mismatch");
   for(unsigned row=y;row<y+8;row++)s.renderRow(int(row),0,320,pixels.data()+row*320);
  }
  require(s.projectionComplete(),"incomplete native frame");s.endFrame();
  const double elapsed=std::chrono::duration<double,std::micro>(Clock::now()-t0).count();
  require(before==s.game().stateHash()&&scene==sceneHash(s.game()),"render mutated scene or camera");
  bool indexed=true;for(size_t k=0;k<pixels.size();k++){uint16_t v=pixels[k];wire[2*k]=uint8_t(v>>8);wire[2*k+1]=uint8_t(v);auto at=colors.find(v);if(at==colors.end())indexed=false;else indices[k]=at->second;}
  const auto prefix=std::to_string(i);bytes(out/(prefix+".rgb565"),wire.data(),wire.size());if(indexed)bytes(out/(prefix+".index8"),indices.data(),indices.size());
  metadata<<i<<','<<(uint64_t(i)*1000000/fps)<<','<<elapsed<<','<<pose.x<<','<<pose.feet<<','<<pose.z<<','<<pose.heading<<','<<pose.pitch<<','<<scene<<','<<before<<','<<s.game().frameSteps()<<",76800,"<<s.game().traversable(pose.x,pose.feet,pose.z)<<'\n';
 }
 require(metadata.good(),"metadata write failed");std::cout<<"scene="<<name()<<" motion="<<motion<<" frames="<<((count-frame_start+frame_step-1)/frame_step)<<" native_pixels_per_frame=76800 physical=false\n";return 0;
}catch(const std::exception& e){std::cerr<<"corpus FAIL "<<e.what()<<'\n';return 1;}}
