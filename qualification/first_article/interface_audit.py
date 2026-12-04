"""Fail-closed source reconciliation; not a runtime or electrical test."""
import argparse,csv,json,re
from pathlib import Path
from preflight import require,git,write_json
def audit(repo):
    hw=repo/"hardware/rp2350/dual-cordwood"
    cm=repo/"runtime/compute"
    with (hw/"kicad/pinmap-reva.csv").open(newline="",encoding="utf-8") as f:
        pinmap={r["gpio"]:r for r in csv.DictReader(f)}
    resources=json.loads((cm/"transport-resources.json").read_text())
    c=(cm/"pico/cm_pio_link.c").read_text()
    # Parse actual C base/offset assignment. Refuse rather than infer changed source syntax.
    bases=re.search(r"uint8_t\s+b\s*=\s*r==CM_PIO_WORKER0\?(\d+):(\d+);",c)
    require(bases,"worker base assignment changed")
    names={"sck":"SCK","cs":"CS_N","mosi":"MOSI","miso":"MISO","req":"REQ","ready":"READY","stop":"STOP","done":"DONE"}
    outputs={"sck","cs","mosi","req","stop"}
    ports=[]
    for i,b in enumerate(map(int,bases.groups())):
        actual={}
        for field,signal in names.items():
            m=re.search(r"d->"+field+r"=b(?:\+(\d+))?;",c)
            require(m,"missing actual assignment "+field)
            gpio=b+int(m[1] or "0"); actual[signal.lower()]=gpio
            row=pinmap["GP"+str(gpio)]
            require(row["net"]==f"W{i}_{signal}" and row["direction"]==("out" if field in outputs else "in"),"worker mapping "+str(row))
            require(resources["worker_ports"][i][signal.lower()]==gpio,"worker resource ledger "+field)
        ports.append(actual)
    for field,signal,direction,resource in (("mosi","PEER_TX","out","tx"),("miso","PEER_RX","in","rx"),
                                            ("sck","PEER_CLK","T0-out-T1-in","clock"),("ready","PEER_READY","T0-in-T1-out","ready")):
        m=re.search(r"d->"+field+r"=(\d+);",c)
        require(m,"peer pin assignment missing "+field)
        gpio=int(m[1]);row=pinmap["GP"+str(gpio)]
        require(row["net"]==signal and row["direction"]==direction and resources["peer"][resource]==gpio,"peer pin mismatch "+signal)
    for n in (1,):
        require(pinmap["GP"+str(n)]["net"]=="UNASSIGNED","reserved pin reassigned")
    iso=(cm/"targets/rp2350-qmi/rp2350_qmi.h").read_text()
    for n,net,direction,key in ((2,"QMI_REQUEST","out","REQUEST"),(3,"FIXTURE_PERMIT","in","FIXTURE"),(24,"PG_OK","in","PG"),(25,"ISO_EN","in","GATE")):
        require(pinmap["GP"+str(n)]["net"]==net and pinmap["GP"+str(n)]["direction"]==direction,"ISO005 GPIO ledger mismatch")
        require(re.search(r"#define ISO005_GPIO_"+key+r"\s+"+str(n)+r"u\b",iso),"ISO005 firmware pin mismatch")
        require(resources["psram"]["isolation_gpio"][key.lower()]==n,"ISO005 resource mismatch")
    for n,net,direction,key in ((0,"CS1_SELECT","out","CS1"),(26,"TX_TICKET","out","TICKET"),(27,"TX_FAULT","in","FAULT"),(28,"TX_CYCLE","in","CYCLE"),(29,"TX_WINDOW","in","WINDOW")):
        require(pinmap["GP"+str(n)]["net"]==net and pinmap["GP"+str(n)]["direction"]==direction,"005B GPIO ledger mismatch")
        require(re.search(r"#define ISO005B_GPIO_"+key+r"\s+"+str(n)+r"u\b",iso),"005B firmware GPIO mismatch")
        require(resources["psram"]["interlock_gpio"][key.lower()]==n,"005B resource mismatch")
    require(resources["management"]["uart"] is None and resources["management"]["tx"] is None and resources["management"]["rx"] is None,
            "reserved UART conflicts with electrical source")
    for token in ("d->pio=pio0","d->pio=pio1","pio_claim_unused_sm(d->pio,false)","d->dma_tx=dma_claim_unused_channel(false)",
                  "d->dma_rx=dma_claim_unused_channel(false)","output(d->cs,true)","output(d->req,false)",
                  "output(d->stop,false)","input(d->ready)","input(d->done)","gpio_put(d->stop,true)","CM_PIO_WAIT_ACK"):
        require(token in c,"driver contract changed: "+token)
    require(resources["per_link"]["dma_channels"]==2 and resources["per_link"]["pio_state_machines"]==1,"per-link resource contract")
    require(resources["per_rp_maximum"]["dma_channels"]==6 and resources["per_rp_maximum"]["pio_state_machines"]==3,"maximum resource ledger")
    targets={}
    for target in ("rp2350-qmi","rp2350-machine","rp2350-transport"):
        config=(cm/"targets"/target/"CMakeLists.txt").read_text()
        for pattern in (r"pico_set_binary_type\(\S+ no_flash\)",r"pico_enable_stdio_usb\(\S+ 0\)",
                        r"pico_enable_stdio_uart\(\S+ 0\)",r"PICO_RUNTIME_NO_INIT_PSRAM=1",r"PICO_AUTO_DETECT_PSRAM=0"):
            require(re.search(pattern,config),"SRAM/SWD startup contract "+target+" "+pattern)
        if target!="rp2350-transport":
            require(re.search(r'option\(CM_\w+_EXPERIMENTAL "[^"]+" OFF\)',config),"safe default missing "+target)
        targets[target]="SRAM/SWD no_flash; USB/UART disabled; PSRAM auto-init disabled"
    s3=(cm/"targets/esp32s3/main/main.c").read_text()
    pins={k:int(v) for k,v in re.findall(r"PIN_(CS|MOSI|SCK|MISO|REQ|READY|STOP|DONE)=(\d+)",s3)}
    require(pins=={"CS":10,"MOSI":11,"SCK":12,"MISO":13,"REQ":4,"READY":5,"STOP":6,"DONE":7},"S3 silicon mapping changed; reconcile fixture")
    require("spi_slave_initialize(SPI2_HOST,&bus,&sl,SPI_DMA_CH_AUTO)" in s3,"S3 SPI/DMA changed")
    return {"source":git(repo,"rev-parse","HEAD"),"tree":git(repo,"rev-parse","HEAD^{tree}"),
            "status":"PASS","scope":"source contract only","worker_ports":ports,"s3_silicon_gpio":pins,"targets":targets,
            "unqualified":["actual connector-to-S3 silicon wiring","ROM reset behavior","pad waveforms","DMA runtime ownership and high-water","physical peer link"],
            "physical_admission":False}
if __name__=="__main__":
    p=argparse.ArgumentParser();p.add_argument("--repo",type=Path,default=Path("."));p.add_argument("--output",type=Path,required=True)
    a=p.parse_args();r=audit(a.repo.resolve());write_json(a.output,r);print(json.dumps(r,indent=2))
