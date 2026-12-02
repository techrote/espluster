#!/usr/bin/env python3
"""Reject balanced-but-multiple-root KiCad files that native export can truncate."""
import argparse,json,re
from pathlib import Path
class Node(list):
    def __init__(self,values,start,end):
        super().__init__(values);self.start=start;self.end=end

def parse_many(text):
    tokens=list(re.finditer(r'"(?:\\.|[^"\\])*"|[()]|[^\s()]+',text));i=0
    def one():
        nonlocal i
        if i>=len(tokens):raise ValueError('Unexpected end of file')
        token=tokens[i];i+=1;value=token.group()
        if value==')':raise ValueError('Unmatched closing parenthesis')
        if value!='(':
            return json.loads(value) if value.startswith('"') else value
        children=[]
        while i<len(tokens) and tokens[i].group()!=')':children.append(one())
        if i==len(tokens):raise ValueError('Unclosed expression')
        end=tokens[i].end();i+=1;return Node(children,token.start(),end)
    roots=[]
    while i<len(tokens):roots.append(one())
    return roots

def parse(text):
    roots=parse_many(text)
    if len(roots)!=1 or not isinstance(roots[0],Node):raise ValueError('Expected exactly one root expression')
    return roots[0]

def check(path):
    node=parse(path.read_text())
    if not node or node[0]!='kicad_sch':raise ValueError('Expected kicad_sch root')
    libraries=[n for n in node if isinstance(n,Node) and n and n[0]=='lib_symbols']
    if len(libraries)!=1:raise ValueError('Expected one library cache')
    cached={n[1] for n in libraries[0][1:] if isinstance(n,Node) and n[0]=='symbol'}
    for n in node:
        if isinstance(n,Node) and n and n[0]=='symbol':
            ids=[v[1] for v in n if isinstance(v,Node) and v[0]=='lib_id']
            if len(ids)!=1:raise ValueError('Library definition escaped lib_symbols, or placed symbol lacks lib_id')
            if ids[0] not in cached:raise ValueError('Placed symbol missing library cache: '+ids[0])
    return {'file':path.name,'symbols':sum(isinstance(n,Node) and n and n[0]=='symbol' for n in node),
            'sheets':sum(isinstance(n,Node) and n and n[0]=='sheet' for n in node)}

def self_test():
    for bad in ('(kicad_sch (lib_symbols)) (symbol (at 1 2))','(kicad_sch))','(kicad_sch','x (kicad_sch)'):
        try:parse(bad)
        except ValueError:pass
        else:raise AssertionError('Accepted malformed structure: '+bad)
    assert parse('(kicad_sch (text "parentheses () remain quoted"))')[0]=='kicad_sch'
    print('structure regression PASS: early root close, unmatched delimiters, quoted data')

if __name__=='__main__':
    p=argparse.ArgumentParser();p.add_argument('--self-test',action='store_true');a=p.parse_args()
    if a.self_test:self_test()
    root=Path(__file__).resolve().parents[1]/'kicad'
    results=[check(f) for f in sorted(root.glob('*.kicad_sch'))]
    print(json.dumps({'single_root_pass':True,'files':results},indent=2))
