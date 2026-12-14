# Generator used to create the fuzz command files in test/data.
# Run from a directory containing corpus1.txt (Opticks lines) / tf1.txt.
import random,sys
random.seed(int(sys.argv[1])); N=int(sys.argv[2])
pairs=['AA','AH','AX','AY','AE','EH','AW','EY','AO','DH','DX','OY','ZH','UH','OW','IH','IX','IY','UW','TH','TX','SH','KX','PX','ER','NG','CH','WH']
singles=list('bdfghjklmnprstvwyzKPTBDGQ[]')+[' ','.',',','?','!','-','  ','_']
special=['S0','S5','S9','V0','V3','V9','D0','#','<','>','@','A','E','I','O','U','0','1','2','3','4','5','6','7','8','9','98','12','/','~','^','=','*','(',')','\'','"',';',':','&','%','$','+','{','}','|','`']
toks=pairs*3+singles*2+special
for i in range(N):
    L=random.randint(1,random.choice([10,40,120,250]))
    s=''
    while len(s)<L:
        r=random.random()
        if r<0.02: s+=chr(random.randint(32,126))
        elif r<0.003: s+=chr(random.randint(1,255))
        else: s+=random.choice(toks)
    s=s[:255]
    if random.random()<0.7: p=(random.randint(0,1),random.randint(0,9),random.randint(0,9),random.randint(0,9))
    else: p=(random.choice([0,1,2,255,256]),random.randint(-3,12),random.randint(-3,12),random.randint(-3,12))
    print('H %d %d %d %d|%s'%(p+(s,)))
