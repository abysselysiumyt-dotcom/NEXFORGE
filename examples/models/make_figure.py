# SPDX-License-Identifier: Apache-2.0
"""Makes a simple figure to try rigging with: python3 make_figure.py figure.glb

It is melted together from capsules, and was not taken from anywhere. Needs the packages numpy,
scikit-image, trimesh and fast-simplification.
"""
import sys

import numpy as np, trimesh
from skimage import measure
caps=[((0,1.02,0),(0,1.30,0),.115),((-.07,.98,0),(.07,.98,0),.115),((-.13,1.34,0),(.13,1.34,0),.085),((0,1.40,0),(0,1.50,0.005),.050),((0,1.615,.015),(0,1.68,.01),.098)]
for s in (1,-1):
    caps+=[((s*.17,1.36,0),(s*.42,1.36,-.01),.050),((s*.42,1.36,-.01),(s*.66,1.36,0),.040),((s*.66,1.36,0),(s*.78,1.355,.005),.036),
      ((s*.70,1.35,.02),(s*.745,1.345,.06),.016),
      ((s*.085,.92,0),(s*.095,.50,.01),.073),((s*.095,.50,.01),(s*.10,.10,-.015),.050),((s*.10,.055,-.03),(s*.105,.045,.13),.042)]
n=150; lo=np.array([-.9,-.06,-.25]); hi=np.array([.9,1.85,.25]); h=.0125
ax=[np.arange(lo[i],hi[i],h) for i in range(3)]
P=np.stack(np.meshgrid(*ax,indexing='ij'),-1)
k=40.; acc=np.zeros(P.shape[:3])
for a,b,r in caps:
    a=np.array(a);b=np.array(b);d=b-a;t=np.clip(((P-a)@d)/(d@d),0,1)
    acc+=np.exp(-k*(np.linalg.norm(P-(a+t[...,None]*d),axis=-1)-r))
f=-np.log(acc+1e-30)/k
v,t,_,_=measure.marching_cubes(f,0,spacing=(h,)*3); v+=lo; v[:,1]-=v[:,1].min()
m=trimesh.Trimesh(v,t); 
if m.volume<0: m.invert()
m=m.simplify_quadric_decimation(face_count=9000) if hasattr(m,'simplify_quadric_decimation') else m
print(len(m.vertices),len(m.faces),m.bounds,m.is_watertight)
m.visual=trimesh.visual.TextureVisuals(material=trimesh.visual.material.PBRMaterial(baseColorFactor=[205,120,70,255],metallicFactor=0.0,roughnessFactor=.55))
m.vertex_normals
m.export(sys.argv[1], include_normals=True)
