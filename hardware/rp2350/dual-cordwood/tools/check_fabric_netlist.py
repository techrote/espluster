#!/usr/bin/env python3
"""Verify native KiCad XML connectivity, including physical header pin numbers.

The source checks deliberately cannot substitute for this exported pin graph.
Direction ownership is a firmware contract; passive/bidirectional symbols alone
cannot establish that only M0 drives the peer clock or only M1 drives READY.
"""
import argparse
import csv
from pathlib import Path
import xml.etree.ElementTree as ET


def check(path):
    root = ET.parse(path).getroot()
    pins = {}
    for net in root.findall('./nets/net'):
        for node in net.findall('node'):
            key = (node.attrib['ref'], node.attrib['pin'])
            assert key not in pins, ('duplicate exported pin', key)
            pins[key] = net.attrib['name']

    def pin(ref, number, expected):
        actual = pins.get((ref, str(number)))
        assert actual == expected, (ref, number, expected, actual)

    signals = ['SCK', 'CS_N', 'MOSI', 'MISO', 'REQ', 'READY', 'STOP', 'DONE']
    physical_pins = [[7, 8, 9, 10, 12, 13, 14, 15],
                     [16, 17, 18, 19, 27, 28, 29, 31]]
    for tile, rp, headers in [(0, 'U1', ['J101', 'J102']),
                               (1, 'U11', ['J201', 'J202'])]:
        for worker, header in enumerate(headers):
            series = 401 + tile * 8 + worker * 4
            for index, signal in enumerate(signals):
                name = f'M{tile}_W{worker}_{signal}'
                pin(rp, physical_pins[worker][index], name)
                if signal in ('SCK', 'CS_N', 'MOSI', 'STOP'):
                    resistor = 'R' + str(series)
                    series += 1
                    pin(resistor, 1, name)
                    pin(resistor, 2, name + '_PHY')
                    pin(header, index + 1, name + '_PHY')
                else:
                    pin(header, index + 1, name)
            pin(header, 9, 'V3V3')
            pin(header, 10, 'GND')

    peer = [('R417', 'U1', 32, 'U11', 33, 'M0_PEER_TX', 1),
            ('R418', 'U11', 32, 'U1', 33, 'M1_PEER_TX', 2),
            ('R419', 'U1', 34, 'U11', 34, 'M0_PEER_CLK', 3)]
    for resistor, tx, txpin, rx, rxpin, name, header_pin in peer:
        pin(tx, txpin, name)
        pin(resistor, 1, name)
        pin(resistor, 2, name + '_PHY')
        pin(rx, rxpin, name + '_PHY')
        pin('J401', header_pin, name + '_PHY')
    for rp in ('U1', 'U11'):
        pin(rp, 35, 'PEER_READY')
    for ref, number, net in [('J401', 4, 'PEER_READY'), ('J401', 5, 'V3V3'),
                              ('J401', 6, 'GND'), ('J501', 1, 'V3V3'),
                              ('J501', 2, 'GND')]:
        pin(ref, number, net)
    for cap in ('C501', 'C502'):
        pin(cap, 1, 'V3V3')
        pin(cap, 2, 'GND')
    bias = []
    for tile in range(2):
        for worker in range(2):
            for signal, rail in [('CS_N_PHY', 'V3V3'), ('REQ', 'GND'),
                                 ('READY', 'GND'), ('STOP_PHY', 'GND'), ('DONE', 'GND')]:
                bias.append((f'M{tile}_W{worker}_{signal}', rail))
    bias += [('M0_PEER_CLK_PHY', 'GND'), ('PEER_READY', 'GND')]
    components = {c.attrib['ref']: c for c in root.findall('./components/comp')}
    for index, (signal, rail) in enumerate(bias):
        ref = 'R' + str(601 + index)
        pin(ref, 1, signal)
        pin(ref, 2, rail)
        assert components[ref].findtext('value') == '47k', ref
    bom_path = Path(__file__).resolve().parents[1] / 'bom-engineering.csv'
    with bom_path.open() as source:
        rows = list(csv.DictReader(source))
    bom = {ref for row in rows for ref in row['Designator'].split()}
    assert bom == set(components), ('engineering BOM coverage',
                                     sorted(set(components) - bom), sorted(bom - set(components)))
    assert all(int(row['Qty']) == len(row['Designator'].split()) for row in rows)
    print('PASS native fabric: four numbered worker headers, 19 series paths, '
          'fixed peer connectivity, 22 idle biases and complete engineering BOM references')


if __name__ == '__main__':
    parser = argparse.ArgumentParser()
    parser.add_argument('netlist', help='Native kicadxml export')
    args = parser.parse_args()
    check(args.netlist)
