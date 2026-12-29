import pcbnew,sys,math,numpy as np
mm=pcbnew.ToMM; b=pcbnew.LoadBoard(sys.argv[1]); fp={f.GetReference():f for f in b.GetFootprints()}
# maille 0,1 mm du cuivre reel (pistes + zones + pastilles), 0,5 mOhm/carre externe (35 um), 1,1 interne (17 um)
LY=[pcbnew.F_Cu,pcbnew.In2_Cu,pcbnew.In3_Cu,pcbnew.B_Cu]; RS=[.5e-3,1.1e-3,1.1e-3,.5e-3]; G=.1
def solve(net,A,B,I):
    W=[]; 
    ps=[pcbnew.SHAPE_POLY_SET() for _ in LY]
    for t in b.GetTracks():
        if t.GetNetname()==net:
            for i,l in enumerate(LY):
                if t.IsOnLayer(l): t.TransformShapeToPolygon(ps[i],l,0,pcbnew.FromMM(.005),pcbnew.ERROR_INSIDE)
    for f in b.GetFootprints():
        for p in f.Pads():
            if p.GetNetname()==net:
                for i,l in enumerate(LY):
                    if p.IsOnLayer(l): p.TransformShapeToPolygon(ps[i],l,0,pcbnew.FromMM(.005),pcbnew.ERROR_INSIDE)
    for z in b.Zones():
        if z.GetNetname()==net:
            for i,l in enumerate(LY):
                if z.IsOnLayer(l): ps[i].Append(z.GetFilledPolysList(l))
    nx,ny=1200,1220; idx=-np.ones((4,ny,nx),int); cells=[]
    from itertools import product
    for i,p in enumerate(ps):
        p.Simplify()
        for o in range(p.OutlineCount()):
            O=p.Outline(o); P=[(mm(O.CPoint(k).x)-77,mm(O.CPoint(k).y)-40) for k in range(O.PointCount())]
            HO=[[(mm(p.Hole(o,h).CPoint(k).x)-77,mm(p.Hole(o,h).CPoint(k).y)-40) for k in range(p.Hole(o,h).PointCount())] for h in range(p.HoleCount(o))]
            y0,y1=min(q[1] for q in P),max(q[1] for q in P)
            for r in range(int(y0/G),int(y1/G)+1):
                y=r*G+.05; X=[]
                for R in [P]+HO:
                    for (xa,ya),(xb,yb) in zip(R,R[1:]+R[:1]):
                        if (ya>y)!=(yb>y): X.append((xb-xa)*(y-ya)/(yb-ya)+xa)
                X.sort()
                for u,v in zip(X[::2],X[1::2]):
                    for c in range(math.ceil((u-.05)/G),math.floor((v-.05)/G)+1):
                        if idx[i,r,c]<0: idx[i,r,c]=len(cells); cells.append((i,r,c))
    n=len(cells); E=[]
    for k,(i,r,c) in enumerate(cells):
        for d in((0,1),(1,0)):
            m=idx[i,r+d[0],c+d[1]]
            if m>=0: E.append((k,m,1/RS[i]))
    for t in b.GetTracks():
        if t.GetNetname()==net and t.GetClass()=='PCB_VIA':
            r,c=int((mm(t.GetPosition().y)-40)/G),int((mm(t.GetPosition().x)-77)/G); K=[idx[i,r,c] for i in range(4) if idx[i,r,c]>=0]
            for a,z in zip(K,K[1:]): E.append((a,z,1/.6e-3))
    E=np.array(E); a=E[:,0].astype(int); z=E[:,1].astype(int); g=E[:,2]
    def pad(L):
        out=[]
        for ref,num in L:
            for p in fp[ref].Pads():
                if p.GetNumber()==num:
                    bb=p.GetBoundingBox()
                    for r in range(int((mm(bb.GetTop())-40)/G),int((mm(bb.GetBottom())-40)/G)+1):
                        for c in range(int((mm(bb.GetLeft())-77)/G),int((mm(bb.GetRight())-77)/G)+1):
                            for i in range(4):
                                if p.IsOnLayer(LY[i]) and idx[i,r,c]>=0: out.append(idx[i,r,c])
        return np.array(sorted(set(out)))
    s,t=pad(A),pad(B); fixed=np.zeros(n,bool); fixed[s]=fixed[t]=True; v=np.zeros(n); v[s]=1; fr=~fixed
    D=np.bincount(a,g,n)+np.bincount(z,g,n); D[D==0]=1
    Ax=lambda x: D*x-np.bincount(a,g*x[z],n)-np.bincount(z,g*x[a],n)
    x=v.copy(); r=-Ax(x); r[~fr]=0; q=r/D; p=q.copy(); rz=r@q
    for it in range(6000):
        Ap=Ax(p); Ap[~fr]=0; al=rz/(p@Ap); x+=al*p; r-=al*Ap; q=r/D; rn=r@q
        if rn<1e-12*abs(rz) or rn<1e-16: break
        p=q+rn/rz*p; rz=rn
    cur=Ax(x)[s].sum(); R=1/cur; print(net,A,'->',B[0][0],'%.1f mOhm ; %.0f mV a %.1f A'%(R*1e3,R*I*1e3,I))
solve('+3V3',[('U7','4'),('U7','5')],[('C206','1')],2)
solve('VSW',[('Q3','3')],[('U7','10'),('U7','11')],2); solve('VSYS',[('U1','10'),('U1','11')],[('Q3','2')],2)
solve('VBAT',[('Q5','2')],[('U1','2'),('U1','3')],2); solve('VBUS',[('J1','A9B4'),('J1','B9A4')],[('U1','13')],1.3); solve('BAT_RAW',[('J2','2')],[('Q5','3')],2)
