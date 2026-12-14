# Generator used to create the fuzz command files in test/data.
# Run from a directory containing corpus1.txt (Opticks lines) / tf1.txt.
import random,sys
random.seed(int(sys.argv[1])); N=int(sys.argv[2])
texts=[l for l in open('tf1.txt').read().split('\n') if l][:2000]+[l for l in open('corpus1.txt').read().split('\n') if l][:1000]
dwords=['hello','world','the','NASA','computer','Smith','a','I','sbtalker','creative','blaster','x','fox','dog','quick']
phons=['hEHlOW','w3ERld','DHIY','nAEsAX','kAXmpyUWDXER','smIHTH','EY','AY','EHsbIYtAOkER','kr4IYEYtIHv','blAEstER','EHks','fAAks','d5AOg','kwIHk','5DHAX4kAEt']
out=[]
for i in range(N):
    r=random.random()
    if r<0.08:
        out.append('V %d %d %d %d %d'%(random.randint(0,1),random.randint(0,1),random.randint(0,9),random.randint(0,9),random.randint(0,9)))
    elif r<0.13:
        out.append('A %s|%s'%(random.choice(dwords),random.choice(phons)))
    elif r<0.15:
        out.append('R %s'%random.choice(dwords))
    elif r<0.16:
        out.append('C')
    elif r<0.5:
        t=random.choice(texts)
        if random.random()<0.3: t=' '.join(random.choice(dwords) for _ in range(random.randint(1,6)))+' '+t
        out.append('T '+t[:255])
    else:
        t=random.choice(texts)
        if random.random()<0.3: t=' '.join(random.choice(dwords) for _ in range(random.randint(1,6)))+' '+t
        if random.random()<0.2: t='<<'+random.choice(['P3','S8','V2','F','M','T','B','P9S1','7'])+'>>'+t+'>>'
        out.append('W '+t[:255])
print('\n'.join(out))
