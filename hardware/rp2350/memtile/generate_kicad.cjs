// Deterministic native KiCad source from physical graph and explicit virtual declarations.
const fs=require('node:fs');const path=require('node:path');
function generate(g){
 let id=1;const uid=()=>`4a000000-0000-4000-8000-${String(id++).padStart(12,"0")}`;
 const root=uid(),child=uid(),sheet=uid(),project="memtile-carrier";
 const q=s=>JSON.stringify(String(s)),v=x=>Number(x.toFixed(4)),xy=(x,y)=>`${v(x)} ${v(y)}`,snap=x=>Math.round(x/1.27)*1.27;
 const ef=(s=1.016,extra="")=>`(effects (font (size ${s} ${s})) ${extra})`;
 const prop=(name,val,x,y,extra="")=>`(property ${q(name)} ${q(val)} (at ${xy(x,y)} 0) ${ef(1.016,extra)})`;
 const pinTypes={P:"passive",W:"power_in",w:"power_out",I:"input",O:"output",B:"bidirectional",N:"no_connect"};
 const all=g.components.concat(g.power_declarations.map((f,i)=>({ref:"#FLG0"+(101+i),symbol:"PWR_DECL",value:"PWR_FLAG",fp:"",pins:[{n:1,name:"PWR",net:f.net,type:"w"}],x:f.x,y:f.y,section:f.section,virtual:true})));
 const uniq={};for(const c of all)uniq[c.symbol]??=c;
 function shape(c){const n=c.pins.length,left=Math.ceil(n/2),right=n-left;const halfW=(n>4?10:4)*1.27,halfH=(Math.max(left,right)+1)*1.27;return {halfW,halfH,pins:c.pins.map((p,i)=>{const l=i<left,j=l?i:i-left,count=l?left:right;return {...p,x:(l?-1:1)*(halfW+5.08),y:(count-1-2*j)*1.27,angle:l?0:180};})};}
 function lib(c,embedded){const s=shape(c),prefix=c.virtual?"#FLG":c.ref.match(/^[A-Z]+/)[0],pop=c.virtual?"no":"yes";return `(symbol ${q((embedded?"MemTile:":"")+c.symbol)} (pin_names (offset 0.508)) (in_bom ${pop}) (on_board ${pop})
 ${prop("Reference",prefix,0,s.halfH+2.54,c.virtual?"hide":"")} ${prop("Value",c.symbol,0,-s.halfH-2.54)} ${prop("Footprint","",0,0,"hide")} ${prop("Datasheet","",0,0,"hide")}
 (symbol ${q(c.symbol+"_0_1")} (rectangle (start ${xy(-s.halfW,s.halfH)}) (end ${xy(s.halfW,-s.halfH)}) (stroke (width 0.254) (type default)) (fill (type background))))
 (symbol ${q(c.symbol+"_1_1")} ${s.pins.map(p=>`(pin ${pinTypes[p.type]} line (at ${xy(p.x,p.y)} ${p.angle}) (length 5.08) (name ${q(p.name)} ${ef(1.016)}) (number ${q(p.n)} ${ef(1.016)}))`).join("\n")}) )`;}
 function wire(x,y,x2,y2){return `(wire (pts (xy ${xy(x,y)}) (xy ${xy(x2,y2)})) (stroke (width 0) (type default)) (uuid ${uid()}))`;}
 function label(n,x,y,angle=0){return `(label ${q(n)} (at ${xy(x,y)} ${angle}) ${ef(1.016,`(justify ${angle===180?"right":"left"} bottom)`)} (uuid ${uid()}))`;}
 function instance(c,sec){const x=snap(c.x*.0254),y=snap(c.y*.0254),s=shape(c),path=sec==="root"?`/${root}`:`/${root}/${sheet}`,pop=c.virtual?"no":"yes";let out=`(symbol (lib_id ${q("MemTile:"+c.symbol)}) (at ${xy(x,y)} 0) (unit 1) (in_bom ${pop}) (on_board ${pop}) (dnp no) (uuid ${uid()})
 ${prop("Reference",c.ref,x,y-s.halfH-3.81,c.virtual?"hide":"")} ${prop("Value",c.value,x,y+s.halfH+3.81)} ${prop("Footprint",c.fp,x,y,"hide")} ${prop("Datasheet","",x,y,"hide")} ${s.pins.map(p=>`(pin ${q(p.n)} (uuid ${uid()}))`).join("\n")} (instances (project ${q(project)} (path ${q(path)} (reference ${q(c.ref)}) (unit 1)))))\n`;
 for(const p of s.pins){const px=x+p.x,py=y-p.y;if(p.net===null){out+=`(no_connect (at ${xy(px,py)}) (uuid ${uid()}))\n`;continue;}const ex=px+(p.x<0?-5.08:5.08);out+=wire(px,py,ex,py)+label(p.net,ex,py,p.x<0?180:0)+"\n";}return out;}
 function schematic(sec){const cs=all.filter(c=>c.section===sec);const seen=[...new Set(cs.map(c=>c.symbol))];let out=`(kicad_sch (version 20230121) (generator eeschema) (uuid ${sec==="root"?root:child}) (paper "A2") (title_block (title ${q((g.title||"MT-A0 F0")+" — "+sec+" — DRAFT / HOLD")}) (rev ${q(g.title?"B0":"A0")})) (lib_symbols ${seen.map(k=>lib(uniq[k],true)).join("\n")})\n`;
 out+=cs.map(c=>instance(c,sec)).join("\n");
 if(sec==="root"){const x=203.2,y=25.4,w=76.2,h=Math.max(182.88,5.08*(g.ports.length+2));out+=`(sheet (at ${xy(x,y)}) (size ${xy(w,h)}) (stroke (width 0.254) (type default)) (fill (color 0 0 0 0.0000)) (uuid ${sheet}) ${prop("Sheetname",g.title||"MemTile F0",x,y-2.54,"(justify left bottom)")} ${prop("Sheetfile","memtile.kicad_sch",x,y+h+2.54,"(justify left top)")}
 ${g.ports.map((p,i)=>`(pin ${q(p)} bidirectional (at ${xy(x,y+5.08+i*5.08)} 180) ${ef(1.016,"(justify left)")} (uuid ${uid()}))`).join("\n")} (instances (project ${q(project)} (path ${q("/"+root)} (page "2")))))\n`;
 for(let i=0;i<g.ports.length;i++){const py=y+5.08+i*5.08;out+=wire(x,py,x-12.7,py)+label(g.ports[i],x-12.7,py,180)+"\n";}
 out+=`(sheet_instances (path "/" (page "1")))\n`;
 }else{for(let i=0;i<g.ports.length;i++){const x=457.2,y=25.4+i*5.08;out+=`(hierarchical_label ${q(g.ports[i])} (shape bidirectional) (at ${xy(x,y)} 0) ${ef(1.016,"(justify left)")} (uuid ${uid()}))`+wire(x,y,x-12.7,y)+label(g.ports[i],x-12.7,y,180)+"\n";}}
 return out+")\n";}
 return {"memtile-carrier.kicad_sch":schematic("root"),"memtile.kicad_sch":schematic("tile"),"MemTile.kicad_sym":`(kicad_symbol_lib (version 20220914) (generator kicad_symbol_editor)\n${Object.values(uniq).map(c=>lib(c,false)).join("\n")}\n)\n`};
}
const root=__dirname;const g=JSON.parse(fs.readFileSync(path.join(root,'tile.json'),'utf8'));for(const [name,data] of Object.entries(generate(g)))fs.writeFileSync(path.join(root,name),data);
