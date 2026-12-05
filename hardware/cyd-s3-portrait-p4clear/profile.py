"""Exact shared mm geometry for the double-chamfered outer profile."""
from math import hypot
def bevel(points, setback):
 out=[]
 for a,c,b in zip(points[-1:]+points[:-1],points,points[1:]+points[:1]):
  for v in (a,b):
   l=hypot(v[0]-c[0],v[1]-c[1])
   out.append(tuple(round(c[i]+(v[i]-c[i])*setback/l,6) for i in (0,1)))
 return out
OUTER=bevel(bevel([(0,0),(100,0),(100,100),(0,100)],10),2.0)
