/* (LILFORKgen) MihawkGen removido: os 1,7 MB de pesos da rede sairam do binario. So o Lossless + Guard roda
 * (pipe_upload e pipe_switch recusam qualquer outro modo), entao este array nunca e enviado para a GPU. */
const unsigned int WEIGHTS_LEN = 16;
__attribute__((aligned(16))) const unsigned char WEIGHTS[16] = {0};
