// Independent host FIFO and transaction-accounting model, NOT a PIO simulator.
let assertions = 0;
const check = (x,msg) => {assertions++; if(!x) throw Error(msg);};
for(let n=1;n<=11;n++){
  const words=Math.floor(n/4)+1;
  check(1+words<=4,"TX count+data fit");
  check(words<=4,"RX full+final push fit");
  check((n*8*4+1)/62.5<6,"CE-low cycle bound (assuming no stalls)");
  for(let seed=0;seed<256;seed++){
    const tx=Array.from({length:n},(_,i)=>(seed*37+i*19)&255);
    const tw=Array(words).fill(0);
    for(let i=0;i<n;i++)tw[i>>2]=(tw[i>>2]|(tx[i]<<(24-8*(i%4))))>>>0;
    let rw=[],isr=0,bitcount=0;
    for(let bit=0;bit<n*8;bit++){
      const v=(tw[bit>>5]>>>(31-(bit%32)))&1;
      isr=((isr<<1)|v)>>>0;
      if(++bitcount===32){rw.push(isr);isr=0;bitcount=0;}
    }
    rw.push(isr);
    check(rw.length===words,"RX count");
    for(let i=0;i<n;i++){
      const shift=(i>>2)<(n>>2)?24-8*(i%4):8*(n%4-1-i%4);
      check(((rw[i>>2]>>>shift)&255)===tx[i],"RX unpack");
    }
  }
}
for(let offset=0;offset<2048;offset++)for(const size of [1,7,8,32,255]){
  let o=offset,left=size,total=0;
  while(left){const n=Math.min(left,7,1024-o%1024);check(n>0&&n<=7&&o%1024+n<=1024,"split");o+=n;left-=n;total+=n;}
  check(total===size,"split total");
}
console.log(JSON.stringify({assertions,status:"PASS arithmetic and bit-packing model only"}));
