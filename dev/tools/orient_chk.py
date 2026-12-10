from fractions import Fraction as F
import struct, math
def f32(x): return struct.unpack('<f', struct.pack('<f', x))[0]
def rz(fr):
    # round Fraction toward zero to float32
    if fr == 0: return 0.0
    s = -1 if fr < 0 else 1; a = abs(fr)
    e = math.floor(math.log2(a));
    while F(2)**e > a: e -= 1
    while F(2)**(e+1) <= a: e += 1
    q = F(2)**(e-23)
    m = math.floor(a / q)
    return s * float(m * q)
def rn(fr): return f32(float(fr))
def orient(x0,z0,x1,z1,x2,z2,R):
    t = [F(x0)*F(z1), F(x1)*F(z2), F(x2)*F(z0), F(x0)*F(z2), F(x1)*F(z0), F(x2)*F(z1)]
    if R is None:  # x87 extended ~ exact here
        return float(t[0]+t[1]+t[2]-t[3]-t[4]-t[5])
    t = [R(v) for v in t]
    s = R(F(t[0])+F(t[1])); s = R(F(s)+F(t[2])); s = R(F(s)-F(t[3])); s = R(F(s)-F(t[4])); return R(F(s)-F(t[5]))
P=(f32(6.5),f32(-8.850000381469727))
T1=[(6.5,f32(-9.605966567993164)),(6.5,f32(-8.079375267028809)),(7.0,f32(-8.975966453552246))]
T2=[(6.5,f32(-9.605966567993164)),(6.0,f32(-10.0)),(6.5,f32(-8.079375267028809))]
for name,T in (('T1',T1),('T2',T2)):
    for i in range(3):
        a=T[i]; b=T[(i+1)%3]
        print(name, 'edge',i, 'x87', orient(*P,*a,*b,None), 'RZ', orient(*P,*a,*b,rz), 'RN', orient(*P,*a,*b,rn))
