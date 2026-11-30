// Analytic ceilings, no timing measurements. Decimal MB/s, us.
console.log("kind,clock_MHz,channels,bytes,wire_us,gap_us,aggregate_MBps");
for (const f of [20, 40, 62.5]) {
  for (const c of [1, 2, 4]) {
    // 14 command/address/dummy clocks, 2 clocks per byte, 6 us CE target.
    const n = Math.min(96, Math.floor((6*f-14)/2));
    const t = (14+2*n)/f;
    if (t > 6 || n <= 0) throw Error("invalid model");
    console.log(["qpi_read_assumed",f,c,n,t.toFixed(3),0.5,(c*n/(t+0.5)).toFixed(3)].join(","));
  }
}
for (const f of [5,8,10]) for (const c of [1,2]) {
  const t = 1024*8/f;
  for(const k of [1,2]) console.log(["spi_payload_"+(k===1?"pipeline":"serial"),f,c,960,(k*t).toFixed(3),0,(c*960/(k*t)).toFixed(3)].join(","));
}
