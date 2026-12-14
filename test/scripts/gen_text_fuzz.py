# Generator used to create the fuzz command files in test/data.
# Run from a directory containing corpus1.txt (Opticks lines) / tf1.txt.
import random,sys,re
random.seed(int(sys.argv[1])); N=int(sys.argv[2])
words=open('corpus1.txt').read().split()
words=[w for w in words if w]
special=['$12.50','$1.01','$3','$0.99','1st','2nd','3rd','4th','22nd','101st','11th','12th','13th','21st','100th','1000th','20th','30th',
 '1/2','3/4','1 1/2','2/3','5/8','10/31/1990','1/1/2000','12-25-89','3:45','12:30:15','24:00','1984','2000','1900','1066','0123','007',
 '(555)','(555) 123-4567','555-1234','1,234','1,000,000','12,345,678','3.14159','0.5','.5','42%','#1','@','&','A&W','+','=','<=','>=','<>','< ','> ',':=',
 '<<P3>>','<<S7>>','<<V2>>','<<M>>','<<F>>','<<B>>','<<T>>','<<P9S1V9>>','<<5>>','<<D3>>','<<~hEHlOW>>','>>','<<','"quoted"','"','(',')',
 'e.g.','i.e.','Dr.','Mr.','Mrs.','St.','U.S.A.','I.B.M.','NASA','FBI','WWW','ABC','x','y','I','a','A','Y','by','my','sky',"don't","it's","John's","Bush's","USA's",
 '!','?','...',';',':','-','--','*','^','~','`','|','\\','/','[',']','{','}','_',"'",'123456789012','99999999999999999999999999999999999999','0','00','000','1000000000',
 'Wh','What','Where','why?','WHY?','Who!','hello!','Stop.','Go;','12th.','1.','The end.']
out=[]
for i in range(N):
    n=random.randint(1,random.choice([3,8,20,40]))
    toks=[]
    for j in range(n):
        r=random.random()
        if r<0.45: toks.append(random.choice(words))
        elif r<0.85: toks.append(random.choice(special))
        elif r<0.9: toks.append(str(random.randint(0,10**random.randint(1,12))))
        elif r<0.95: toks.append(''.join(chr(random.randint(33,126)) for _ in range(random.randint(1,5))))
        else: toks.append(random.choice(words).upper())
    sep=random.choice([' ',' ',' ','  ',', ','. '])
    s=sep.join(toks)
    if random.random()<0.3: s=s.lower()
    if random.random()<0.1: s=s.upper()
    s=s[:255]
    out.append(s)
print('\n'.join(out))
