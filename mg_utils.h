#ifndef MG_UTILS_H
#define MG_UTILS_H

#include <stdlib.h>
#include <stdint.h>

/* =========================================================================
 * UTIL. VECTEUR + STACK sur Type
 * ========================================================================= */

 // Déclare un type de vecteur pour n'importe quelle struct T
#define VEC_DEF(Type, VecName) \
    typedef struct {           \
        Type  *data;           \
        size_t count;          \
        size_t capacity;       \
    } VecName

// Ajoute un élément (alloue/double la capacité automatiquement)
#define vec_push(v, item) do {                                                \
    if ((v)->count >= (v)->capacity) {                                        \
        (v)->capacity = (v)->capacity ? (v)->capacity * 2 : 32;               \
        (v)->data = realloc((v)->data, (v)->capacity * sizeof(*(v)->data));   \
    }                                                                         \
    (v)->data[(v)->count++] = (item);                                         \
} while (0)

#define vec_pop(v, item) do {                                                   \
    if ((v)->count > 0) {                                                       \
        (item) = (v)->data[--(v)->count];                                       \
        break;                                                                  \
    }                                                                           \
} while (0)

// Libère la mémoire
#define vec_free(v) do { \
    free((v)->data);     \
    (v)->data = NULL;    \
    (v)->count = 0;      \
    (v)->capacity = 0;   \
} while (0)

//Reserve size element pour le vecteur
#define vec_reserve(v, size) do {                       \
    if((v)->data)free((v)->data);                       \
    (v)->data = malloc(size * sizeof(*(v)->data));      \
    (v)->count = size;             \
    if ((v)->data) {            \
    (v)->capacity = size;}      \
} while (0)

//Ajoute size element au début du vecteur qui sont mis à zéro
#define vec_front_add(v, size) do {                                                              \
    void* temp = malloc((v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));         \
    if (temp){memset(temp,0,(v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));     \
    memcpy(temp+size * sizeof(*(v)->data),(v)->data,(v)->capacity*sizeof(*(v)->data));           \
    (v)->capacity+=size;(v)->count+=size;free((v)->data);(v)->data = temp;}                      \
} while (0)

//Ajoute size element à la fin du vecteur qui sont mis à zéro
#define vec_back_add(v, size) do {                                                               \
    void* temp = malloc((v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));         \
    if (temp){memset(temp,0,(v)->capacity * sizeof(*(v)->data) + size * sizeof(*(v)->data));     \
    memcpy(temp,(v)->data,(v)->capacity*sizeof(*(v)->data));                                     \
    (v)->capacity+=size;free((v)->data);(v)->data = temp;}                                       \
} while (0)

#endif //MG_UTILS_H

// =========================================================================
// Infini Calc 28 Decembre 2026
// =========================================================================
    
// Arithmetique jusqu'à int32_t = 2^32 / 2 = 2 147 483 648 de décimales
// define INFINICALC_IMPLEMENTATION quelque part et utilises les fonctions
// define INFINICALC_H ailleurs et utilises les fonctions

// 2 100
// 1  10
// 0   1
//-1    .1 
//-2    .01
//-3    .001
//-4    .0001

#ifdef INFINICALC_IMPLEMENTATION
#define INFINICALC_H
#endif 

#ifdef INFINICALC_H

#define VALEUR(nbr,x) ((((x) > -1) && ((x) < nbr->chiffres.count)) ? nbr->chiffres.data[x] - 48 : 0)

VEC_DEF(char,chiffres);

typedef struct nombre
{
    bool negatif;
    //Position de l'unité de puis zero jusque chiffres.count
    //exemple: 100.0 -> unité = 2
    int32_t unite; 
    chiffres chiffres;
}nombre;

// Helpers

void    nombre_clr              (nombre* p_n);
bool    nombre_resize           (nombre* p_n,int32_t entiere,int32_t decimale);
int     nombre_valeur           (nombre* p_n,int32_t pos);
int     nombre_valeur_absolue   (nombre* p_n,int32_t pos);
bool    nombre_magnitude        (nombre* p_a, nombre* p_n);
bool    nombre_compare          (nombre* soustraction, nombre* p_reste, nombre* p_b,int32_t size);
void    nombre_enleve           (nombre* p_a, nombre* p_n);
int32_t nombre_decimale         (nombre* p_n);

//Assignation

void    nombre_egal             (nombre* p_a, nombre* p_n);

// Operations

int     nombre_double           (nombre* p_n);
void    nombre_addition         (nombre* p_a, nombre* p_n, int32_t offset10p);
void    nombre_soustraction     (nombre* p_a, nombre* p_n);
void    nombre_multiplication   (nombre* p_a, nombre* p_b);
void    nombre_division         (nombre* p_dividende, nombre* p_diviseur, nombre* p_reste, int32_t decims);

// Input Output

void    nombre_printf           (nombre* p_n);
void    nombre_from_cstr        (nombre* p_n, const char* str);

#ifdef INFINICALC_IMPLEMENTATION

// Retourne la valeur du chiffre en puissance de dix depuis pos
// zéro = unité, 1 = dixaine, -1= disiéme, 2= centaine, -2 centième
int nombre_valeur(nombre* p_n,int32_t pos)
{
    if(!p_n)return 0;
    if(!p_n->chiffres.capacity)return 0;
    if(pos > (int32_t)p_n->unite)return 0;
    int32_t p = p_n->unite - pos;
    if(p >= p_n->chiffres.count) return 0;
    if(p < 0) return 0;
    return p_n->chiffres.data[p] - 48;
}
// Retourne la valeur du chiffre en puissance de dix depuis pos
// zéro = unité, 1 = dixaine, -1= 0, 2= centaine, -2 0
int nombre_valeur_absolue(nombre* p_n,int32_t pos)
{
    if(!p_n)return 0;
    if(!p_n->chiffres.capacity)return 0;
    if(pos > (int32_t)p_n->unite)return 0;
    uint32_t p = p_n->unite - pos;
    if(p > p_n->unite) return 0;
    return p_n->chiffres.data[p] - 48;
}
// Le nombre est redimensionné 
bool nombre_resize(nombre* p_n,int32_t entiere,int32_t decimale)
{
    uint32_t total = entiere + decimale + 1;
    p_n->unite = entiere - 1;
    if(p_n->chiffres.capacity > total) {
        p_n->chiffres.count = total-1;
        return true;
    }
    vec_reserve(&p_n->chiffres,total);
    p_n->chiffres.count = total-1;
    if(p_n->chiffres.data)return true;
    return false;
}

int32_t nombre_decimale(nombre* p_n)
{
    uint32_t entiere = p_n->unite + 1;
    return p_n->chiffres.count - entiere;
}

int nombre_double(nombre* p_n)
{
    int32_t entiere = p_n->unite + 1;
    int32_t v = 0;
    for(int32_t i= -nombre_decimale(p_n); i < entiere; i++)
    {
        v += nombre_valeur(p_n,i) * 2;
        if(v > 9)
        {
            p_n->chiffres.data[p_n->unite - i] = (v - 10) + 48;
            v = 1;continue; 
        }
        p_n->chiffres.data[p_n->unite - i] = v + 48;
        v = 0;
    }
    if(v)    
    {
        vec_front_add(&p_n->chiffres,1);
        p_n->unite++;
        p_n->chiffres.data[0] = '1';
    }
}
//Assignation p_a = p_n
void nombre_egal(nombre* p_a, nombre* p_n)
{
    if(p_a->chiffres.capacity < p_n->chiffres.capacity)
    {
        vec_reserve(&p_a->chiffres,p_n->chiffres.capacity);
    }
    if(!p_a->chiffres.data)return;
    memcpy(p_a->chiffres.data,p_n->chiffres.data,p_n->chiffres.count);
    p_a->chiffres.count = p_n->chiffres.count;
    p_a->unite = p_n->unite;
    p_a->negatif = p_n->negatif;
    return;
}

void nombre_soustraction(nombre* p_a, nombre* p_n)
{
    if(p_a->negatif)
    {
        if(p_n->negatif)
        {
            p_n->negatif = false;
            return nombre_addition(p_a,p_n,0);// (-a) - (-n) = -(a+n)
        }
        p_n->negatif = true;
        return nombre_addition(p_a,p_n,0);// (-a) - (n) = -(a+(-n))
    }
    if(p_n->negatif)
        {
            p_n->negatif = false;
            return nombre_addition(p_a,p_n,0);// (a) - (-n) = (a+(-n))
        }
    p_n->negatif = true;
    return nombre_addition(p_a,p_n,0);// (a) - (n) = ( (a) + (-n) ) 
}

void nombre_addition(nombre* p_a, nombre* p_b, int32_t offset10p)
{
    nombre result = {0};
    if(p_a->negatif)
        {
        if(!p_b->negatif) {
            nombre_enleve(p_a,p_b); // -a + n = -(|a| - |n|)
            return;
            }
        result.negatif = true;
        }
        else if(p_b->negatif)
            return nombre_enleve(p_a,p_b); // a + -n = a - n
    
    
    nombre* dest = p_a;
    
    int32_t chiffres = (p_a->unite > p_b->unite) ? p_a->unite+1 : p_b->unite+1;
    int32_t decimales = (nombre_decimale(p_a) > nombre_decimale(p_b)) ? nombre_decimale(p_a) : nombre_decimale(p_b);
    nombre_resize(&result,chiffres + offset10p,decimales);
   
    int32_t v = 0;
    int32_t i = -decimales;
    while(i < chiffres + offset10p)
    {
        v += nombre_valeur(p_a,i) + nombre_valeur(p_b,i - offset10p);
        if(v > 9)
        {
            result.chiffres.data[result.unite - i] = (v - 10) + 48;
            v = 1;
            i++;
            continue; 
        }
        result.chiffres.data[result.unite - i] = v + 48;
        v = 0;
        i++;
    }
    if(v)    
    {
        vec_front_add(&result.chiffres,1);
        result.unite++;
        result.chiffres.data[0] = '1';
    }
    result.unite-=offset10p;
    nombre_egal(dest,&result);
}

static nombre multiples[9] = {0};

static bool nombre_settable(nombre* p_a)
{
    
    nombre_egal(&multiples[0],p_a); // * 1 
    
    nombre_egal(&multiples[1],p_a); // 2 = 1 
    nombre_double(&multiples[1]); // * 2 

    nombre_egal(&multiples[2],&multiples[1]); // 3 = 2 
    nombre_addition(&multiples[2],p_a,0); // + 1 

    nombre_egal(&multiples[3],&multiples[1]); // 4 = 2 
    nombre_double(&multiples[3]); // * 2 

    nombre_egal(&multiples[4],&multiples[3]); // 5 = 4 
    nombre_addition(&multiples[4],p_a,0); // + 1 

    nombre_egal(&multiples[5],&multiples[2]); // 6 = 3 
    nombre_double(&multiples[5]); // * 2 

    nombre_egal(&multiples[6],&multiples[5]); // 7 = 6
    nombre_addition(&multiples[6],p_a,0); // + 1 

    nombre_egal(&multiples[7],&multiples[3]); // 8 = 4
    nombre_double(&multiples[7]); // * 2

    nombre_egal(&multiples[8],&multiples[7]); // 9 = 8
    nombre_addition(&multiples[8],p_a,0); // + 1 
}

void nombre_multiplication(nombre* p_a, nombre* p_b)
{
    nombre resultat = {0};
    nombre zero = {0};
    nombre_settable(p_a);
    
    
    int32_t chiffres = p_b->unite + 1;
    int32_t decimales = nombre_decimale(p_b);
    int32_t i = -decimales;
    
    while(i < chiffres)
    {
        int v = nombre_valeur(p_b,i);
        if(!v)   
            nombre_addition(&resultat,&zero,1);           
        else
            nombre_addition(&resultat,&multiples[v-1],1);
        i++;
    }
    resultat.unite+=p_b->unite;
    nombre_egal(p_a,&resultat);
}


bool nombre_compare(nombre* soustraction, nombre* p_reste, nombre* p_b,int32_t size)
{
    
    //Taille du nombre a soustraire 
    int32_t total_b = p_b->unite + nombre_decimale(p_b); 
    
    //Différence entre taille fixe calqué sur fois 9 et taille actuelle
    int32_t s = (size - p_b->chiffres.count); 
    
    //Indice on part de la droite et on décrémente vers la gauche : 2 1 0   100     071 : 1 0 -1  142 2 1 0
    int32_t indice = total_b + s; 
    
    //Valeurs de A et de B à comparer: A - B
    int32_t va = 0;
    int32_t vb = 0;
    
    //Reste de la division sous le dividende
    nombre r = {0};
    
    while(indice > -1)  
    {
        va = VALEUR(p_reste,indice);
        vb += VALEUR(p_b,indice-s);
        if( vb > va) {
            vec_push(&r.chiffres,((va+10) - vb));
            vb = 1; //Retenu de soustraction
        }
        else {
            vec_push(&r.chiffres,(va - vb));
            vb = 0;        
        }
        indice--;     
    }
       
    if(!vb)
    {
        soustraction->chiffres.count = 0;
        char v = 0;
        vec_pop(&r.chiffres,v);
        if(v != 0)vec_push(&soustraction->chiffres,v+48);
        while(r.chiffres.count)
        {   
            vec_pop(&r.chiffres,v);
            vec_push(&soustraction->chiffres,v+48);
        }       
        return true;
    }
    return false;
}

// Encore buggué mais renvoi dans dividende = quotient = dividende / diviseur sur x decimales
// et le reste de la division 
void nombre_division(nombre* p_dividende, nombre* p_diviseur, nombre* p_reste, int32_t decims)
{
    nombre quotient = {0};
    nombre zero = {0};

    int32_t total_dividende = p_dividende->unite + nombre_decimale(p_dividende) + 1;
    int32_t total_diviseur = p_diviseur->unite + nombre_decimale(p_diviseur) + 1;
    int32_t i = 0;
    
    nombre_settable(p_diviseur);
    nombre_egal(p_reste,p_dividende);
    while(i < total_dividende + decims)
    {
        bool b = false;
        
        for(int j = 8;j > -2;j--)
        {
            nombre r = {0};
            if( j > -1 )
                    b = nombre_compare(&r,p_reste,&multiples[j],multiples[8].chiffres.count);
            else
                    b = nombre_compare(&r,p_reste,&zero,multiples[8].chiffres.count);                    
            if(b)
            {
                int debug = j+1;
                vec_push(&quotient.chiffres,48+j+1);
                if((i+1) < p_dividende->unite)quotient.unite++;
                nombre_egal(p_reste,&r);
                
                //On abaisse les chiffres suivant
                int32_t k = p_reste->chiffres.count;
                while(p_reste->chiffres.count < multiples[8].chiffres.count)
                {
                    vec_push(&p_reste->chiffres,((VALEUR(p_dividende,i+k))+48));
                    k++;
                }
                vec_free(&r.chiffres);
                break;
            }
        }
        i++;
    }
    
    nombre_egal(p_dividende,&quotient);
    vec_free(&quotient.chiffres);
    return;
}




//La magnitude est plus grande mais le signe ne compte pas
bool nombre_magnitude(nombre* p_a, nombre* p_n)
{
    if(p_a->unite > p_n->unite)return true;
    if(p_a->unite < p_n->unite)return false;

    for(int32_t i=0; i < p_a->chiffres.count; i++)
    {
        if(i < p_n->chiffres.count)
            if(p_a->chiffres.data[i] < p_n->chiffres.data[i])return false;
    }
    return true;
}

void nombre_enleve(nombre* p_a, nombre* p_b)
{
    nombre result = {0};
    nombre* dest = p_a;
    
    int32_t chiffres = (p_a->unite > p_b->unite) ? p_a->unite+1 : p_b->unite+1;
    int32_t decimales = (nombre_decimale(p_a) > nombre_decimale(p_b)) ? nombre_decimale(p_a) : nombre_decimale(p_b);
    nombre_resize(&result,chiffres,decimales);

    int32_t v = 0;
    int32_t i = -decimales;

    while(i < chiffres)
    {
        v += nombre_valeur(p_a,i) - nombre_valeur(p_b,i);
        if(v < 0)
        {
            result.chiffres.data[result.unite - i] = (v + 10) + 48;
            v = -1;i++;continue; 
        }
        result.chiffres.data[result.unite - i] = v + 48;
        v = 0;
        i++;
    }
    if(v)    
    {
        result.chiffres.data[0] = '0';
        result.negatif = false;
    }
    nombre_egal(p_a,&result);
}

void nombre_cleanup(nombre* p_a)
{
    if(!p_a->chiffres.data)return;
    size_t i=0;
    while(i<p_a->unite)
    {
        if(p_a->chiffres.data[i] != 48)break;
        i++;
    }
    if(i)
    {
       size_t j=0;
       p_a->unite -= i;
       p_a->chiffres.count -= i;
       while(j<(p_a->chiffres.count+i))
       {
            p_a->chiffres.data[j] = p_a->chiffres.data[j+i];
            j++;
       }
    }
    i=p_a->chiffres.count - 1;
    while(p_a->chiffres.count > p_a->unite)
    {
        if(p_a->chiffres.data[i--] == 48)
        {
            p_a->chiffres.count--;
            continue;
        }
        break;
    }
    if(p_a->chiffres.count == 0)
    {
        if(p_a->chiffres.data[0] == 48)p_a->negatif = false;
        p_a->chiffres.count=1;
    }
}

void nombre_clr(nombre* p_n)
{
    if(!p_n->chiffres.data)return;
    p_n->chiffres.data[0] = 48;
    p_n->unite = 0;
    p_n->chiffres.count = 1;
    p_n->negatif = false;
}

void nombre_from_cstr(nombre* p_n, const char* str)
{
    if(!str)return;
    nombre_clr(p_n);
    p_n->chiffres.count = 0;
    if(str[0] == '-'){str++;p_n->negatif=true;}
    bool incr_unite = true;
    while(*str)
    {
        if(*str == '.')
            {
                incr_unite = false;
                str++;
            }
        vec_push(&p_n->chiffres,*str);
        if(incr_unite)p_n->unite++;
        str++;
    }
    if(p_n->unite)p_n->unite--;
}

void nombre_printf(nombre* p_n)
{
    nombre_cleanup(p_n);
    int32_t i= 0;
    if(p_n->negatif)printf("-");
    for(; i <= p_n->unite; i++)
        printf("%c", p_n->chiffres.data[i]);
    if(i < p_n->chiffres.count)printf(".");
    for(; i < p_n->chiffres.count; i++)
        printf("%c", p_n->chiffres.data[i]);
}

#endif //INFINICALC_IMPLEMENTATION
#endif //INFINICALC_H
