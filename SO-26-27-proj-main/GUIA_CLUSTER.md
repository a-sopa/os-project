LAB1PC9 

Código para passar do pc para cluster (obrigatorio estar dentro da pasta do projeto):
rsync -avz --exclude='*.o' --exclude='cloudIST' ./ ist1118098@cluster.rnl.tecnico.ulisboa.pt:~/proj-so/

No cluster fazer login para pc:
ssh lab1p9
cd proj-so
make

Sair do pc:
exit

Correr no Cluster:
./cloudIST ...