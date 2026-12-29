import pcbnew,sys,subprocess,json,math
MM=pcbnew.FromMM; mm=pcbnew.ToMM
src,out,limit=sys.argv[1:4]; drc=sys.argv[4] if len(sys.argv)>4 else None
b=pcbnew.LoadBoard(src)
LY=[pcbnew.F_Cu,pcbnew.In2_Cu,pcbnew.In3_Cu,pcbnew.B_Cu]
names=[]; idx={}
def nid(n):
    if not n: return 0
    if n not in idx: idx[n]=len(names)+1; names.append(n)
    return idx[n]
PW={'VSW','VSYS','VBAT','BAT_RAW','VBUS','BB_L1','BB_L2'}; MO={'3V3_EXT','3V3A','SPKL_P','SPKL_N','SPKR_P','SPKR_N','VIB_N'}
bad=0
def edge(x,y):
    dx=max(119.5-x,x-154.5,0); dy=max(106.8-y,y-107.2,0); return min(math.hypot(dx,dy)-1,x-77,197-x,y-40,162-y)
for t in list(b.GetTracks()):
    if t.GetClass()=='PCB_TRACK':
        w=mm(t.GetWidth()); s,e=t.GetStart(),t.GetEnd()
        near=min(edge(mm(s.x+(e.x-s.x)*k/40),mm(s.y+(e.y-s.y)*k/40)) for k in range(41))-w/2
        if w<.1269 or (not t.IsLocked() and near<.403): b.Delete(t); bad+=1
print('pistes écartées',bad)
lines=[]; obj=[]
def item(o,k,net,mask,soft,smd,pts=None,seg=None):
    lines.append('%d %d %d %d %d %d '%(k,net,mask,soft,smd,len(pts) if pts else 0)+(' '.join('%.4f %.4f'%p for p in pts) if pts else '%.4f %.4f %.4f %.4f %.4f'%seg)); obj.append(o)
for t in b.GetTracks():
    n=t.GetNetname(); s,e=t.GetStart(),t.GetEnd(); soft=3 if n in PW or n in('GND','+3V3') else 2 if t.IsLocked() else 1
    if t.GetClass()=='PCB_VIA': item(t,1,nid(n),15,soft,0,seg=(mm(s.x),mm(s.y),mm(s.x),mm(s.y),mm(t.GetWidth(pcbnew.F_Cu))/2))
    else:
        if t.GetLayer() not in LY: continue
        item(t,0,nid(n),1<<LY.index(t.GetLayer()),soft,0,seg=(mm(s.x),mm(s.y),mm(e.x),mm(e.y),mm(t.GetWidth())/2))
want={}
for f in b.GetFootprints():
    for p in f.Pads():
        at=p.GetAttribute(); smd=at in(pcbnew.PAD_ATTRIB_SMD,pcbnew.PAD_ATTRIB_CONN)
        x,y=mm(p.GetPosition().x),mm(p.GetPosition().y)
        if at==pcbnew.PAD_ATTRIB_NPTH or not smd:
            r=mm(max(p.GetDrillSize().x,p.GetDrillSize().y))/2; item(None,3,0 if at==pcbnew.PAD_ATTRIB_NPTH else nid(p.GetNetname()),15,0,0,seg=(x,y,x,y,r))
            if at==pcbnew.PAD_ATTRIB_NPTH: continue
        L=[i for i,l in enumerate(LY) if p.IsOnLayer(l)] if smd else [0,1,2,3]
        if not L: continue
        ps=p.GetEffectivePolygon(LY[L[0]],pcbnew.ERROR_OUTSIDE)
        for k in range(ps.OutlineCount()):
            o=ps.Outline(k); nm=p.GetNetname()
            item(p,2,nid(nm or 'nc_%s_%s_%d'%(f.GetReference(),p.GetNumber(),len(obj))),sum(1<<i for i in L),0,int(smd),pts=[(mm(o.CPoint(i).x),mm(o.CPoint(i).y)) for i in range(o.PointCount())])
            want.setdefault((p.GetNetname(),round(x,2),round(y,2)),len(obj)-1)
for d in b.GetDrawings():
    if d.GetLayer()==pcbnew.Edge_Cuts:
        P=[(lambda c,p0,a:pcbnew.VECTOR2I(int(c.x+(p0.x-c.x)*math.cos(a)-(p0.y-c.y)*math.sin(a)),int(c.y+(p0.x-c.x)*math.sin(a)+(p0.y-c.y)*math.cos(a))))(d.GetCenter(),d.GetStart(),d.GetArcAngle().AsRadians()*k/12) for k in range(13)] if d.ShowShape()=='Arc' else [d.GetStart(),d.GetEnd()]
        for p,q in zip(P,P[1:]): item(None,4,0,15,0,0,seg=(mm(p.x),mm(p.y),mm(q.x),mm(q.y),0.001))
for z in [z for f in b.GetFootprints() for z in f.Zones()]+list(b.Zones()):
    o=z.Outline().Outline(0); pts=[(mm(o.CPoint(i).x),mm(o.CPoint(i).y)) for i in range(o.PointCount())]; m=sum(1<<i for i,l in enumerate(LY) if z.IsOnLayer(l))
    if z.GetIsRuleArea():
        if (z.GetDoNotAllowTracks() or z.GetDoNotAllowVias()) and m: item(None,5,0,m,0,0,pts=pts)
    elif z.GetAssignedPriority(): item(None,6,nid(z.GetNetname()),m,0,0,pts=pts)
item(None,6,nid('GND'),1,0,0,pts=[(95,101.1),(98.2,101.1),(98.2,104.3),(95,104.3)])
W=[]
if drc:
    for v in json.load(open(drc))['unconnected_items']:
        for i in v['items']:
            for n in('GND','+3V3'):
                if '[%s]'%n in i['description'] and i['description'].startswith(('Piste','Via')):
                    k=min((math.hypot(mm(t.GetPosition().x)-i['pos']['x'],mm(t.GetPosition().y)-i['pos']['y']),q) for q,t in enumerate(obj) if t is not None and t.GetNetname()==n and t.GetClass()!='PAD')[1]
                    if k not in W: W.append(k)
                if '[%s]'%n in i['description'] and i['description'].startswith('Pad'):
                    k=want.get((n,round(i['pos']['x'],2),round(i['pos']['y'],2)))
                    if k is None:
                        c=[(math.hypot(a[1]-i['pos']['x'],a[2]-i['pos']['y']),q) for a,q in want.items() if a[0]==n]; k=min(c)[1]
                    if k not in W: W.append(k)
if drc:
    gi=[(k,t.GetPosition()) for k,t in enumerate(obj) if t is not None and t.GetNetname()=='GND']
    via=[p for k,p in gi if obj[k].GetClass()=='PCB_VIA' or (obj[k].GetClass()=='PAD' and obj[k].GetAttribute()==pcbnew.PAD_ATTRIB_PTH)]
    for z in b.Zones():
        if z.GetNetname()!='GND' or z.IsOnLayer(pcbnew.In1_Cu): continue
        l=z.GetFirstLayer(); ps=z.GetFilledPolysList(l)
        for o in range(ps.OutlineCount()):
            c=lambda p: ps.Contains(p,o,0)
            if any(c(p) for p in via): continue
            K=[k for k,p in gi if obj[k].IsOnLayer(l) and obj[k].GetClass()!='PCB_VIA' and (c(p) or (obj[k].GetClass()=='PAD' and ps.Outline(o).Collide(obj[k].GetBoundingBox().Centre() if 0 else p,MM(.6))))]
            K.sort(key=lambda k: obj[k].GetClass()!='PAD')
            if K and K[0] not in W: W.append(K[0])
print('masse/3V3 à relier',len(W))
with open('fin/in.txt','w') as g:
    g.write('%d\n'%len(names))
    for n in names: g.write('%f %f %d %d\n'%(.4 if n in PW else .25 if n in MO else .2 if n.startswith('USB_D') else .15,.4 if n in PW else .225,n in('GND','+3V3'),0))
    g.write('%d\n'%len(lines)+'\n'.join(lines)+'\n%d\n'%len(W)+' '.join(map(str,W))+'\n')
    X=[x.split(',') for x in sys.argv[5:]]
    pd=lambda q: [k for k,o in enumerate(obj) if o is not None and o.GetClass()=='PAD' and o.GetParentFootprint().GetReference()+'.'+o.GetNumber()==q][0]
    g.write('%d\n'%len(X)+''.join('%d %d %s .4\n'%(pd(a),pd(c),w) for a,c,w in X))
r=subprocess.run(['fin/fin','fin/in.txt','fin/out.txt',limit],capture_output=True,text=True)
for l in r.stdout.splitlines():
    p=l.split()
    if 'net' in p: k=p.index('net')+1; p[k]=names[int(p[k])-1]
    print(' '.join(p))
print(r.returncode,r.stderr[-300:])
nd=na=0
for l in open('fin/out.txt'):
    p=l.split()
    if p[0]=='D': b.Delete(obj[int(p[1])]); nd+=1; continue
    k,n,m=map(int,p[1:4]); x1,y1,x2,y2,rr=map(float,p[4:]); na+=1
    V=pcbnew.VECTOR2I
    if k==1: t=pcbnew.PCB_VIA(b); t.SetPosition(V(MM(x1),MM(y1))); t.SetDrill(MM(.4 if rr>.3 else .25)); t.SetWidth(MM(2*rr))
    else: t=pcbnew.PCB_TRACK(b); t.SetStart(V(MM(x1),MM(y1))); t.SetEnd(V(MM(x2),MM(y2))); t.SetWidth(MM(2*rr)); t.SetLayer(LY[[1,2,4,8].index(m)])
    t.SetNet(b.FindNet(names[n-1])); b.Add(t)
print('retirées',nd,'ajoutées',na)
b.BuildConnectivity(); pcbnew.ZONE_FILLER(b).Fill(b.Zones()); b.Save(out)
