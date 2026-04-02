/*********
  Rui Santos & Sara Santos - Random Nerd Tutorials
*********/

#include <Arduino.h>
#include <WiFi.h>
#include <AsyncTCP.h>
#include <ESPAsyncWebServer.h>
#include <ElegantOTA.h>

//http://192.168.0.16/update ULTIMA IP, comando para meter comandos OTA en el navegador (donde levanta el servidor OTA)

const char* ssid = "VTR-6216549";
const char* password = "n4rdVvqptnkf";

AsyncWebServer server(80);


/*Las dos variables anteriores son las que cambiarán de valor según el horario NTP
  Cuando implementemos el riego diferenciado para dia y noche
*/
// *** modificaciones fsm
// --- ESTADOS FSM ---
// Definición de estados FSM
enum Estado {
  APAGADO_NORMAL,
  APAGADO_EMERGENCIA,
  REGANDO,
  ESPERA

};

Estado estadoActual = APAGADO_NORMAL; //Partimos en apagado
int Sensor_WaterLevel = 0;   //Valor de nivel de agua. Variable parte como low (toma valor al hacer read(pin))
int cont_Low = 0;

const int umbral_Low = 3;   //numero de muestras low necesarias para parar la bomba (evita falsos low)
const int PinSensor_WaterLevel = 32; //Pin sensor de nivel de agua (este se lee) 
const int Pump_Water = 18;
;  //BOMBA DE AGUA (luz para testeo)

// ---- TIEMPOS ---- (Despues se ajustaran segun horario NTP al implementar horario diferido dia/noche)
const unsigned long tiempoRiego   = 60UL * 1000UL;  // 75 segundos 
const unsigned long tiempoEspera  = 25UL * 60UL * 1000UL;  // 20 minutos



const unsigned long periodo_LecturaNivelAgua = 500; // ms
const unsigned long periodo_ReintentoBomba = 15000; //Periodo reintento al marcar low level una vez


//varaibles debug
//static unsigned long t_debug = 0;

//---- Variables Timers -----
unsigned long Timer_LecturaNivelAgua;// condicion sera distancia millis de 500 ms
unsigned long Timer_CambioEstado;  //Solo para transiciones entre REGANDO Y ESPERA
unsigned long Timer_ReintentoBomba; 
unsigned long Sum_tiempoRiego = 0;    //variable acumuladora del tiempo de riego  (cuando se interrumpe el riego, toma el valor que tiene Timer_CambioEstado en ese momento, 
//el Timer_CambioEstado se renueva cada vez que entra al estado, por lo que el riego termina cuando  Sum_tiempoRiego + Timer_CambioEstado >= tiempoRiego, momento en el cual el sumador se resetea

//la funcion millis() devuelve en ms el tiempo (se cuenta solo desde que el micro se enciende)

//*** modificaciones FSM



void setup(void) {
  Serial.begin(115200);

  pinMode(Pump_Water, OUTPUT);
  pinMode(PinSensor_WaterLevel, INPUT);
  // Bomba parte apagada (primero verifica si hay agua)
  digitalWrite(Pump_Water, LOW);


  //De aqui abajo es la conexion wifi, OTA y lo demas IoT (No tocar para riego)

  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password);
  Serial.println("");

  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }

  Serial.println("");
  Serial.print("Connected to ");
  Serial.println(ssid);
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());

  server.on("/", HTTP_GET, [](AsyncWebServerRequest *request) {
    request->send(200, "text/plain", "Hi! I am ESP32.");
  });

  server.begin();
  Serial.println("HTTP server started");

  ElegantOTA.begin(&server);

  // INICIALIZAMOS LOS TIMERS
  Timer_LecturaNivelAgua = millis();
  Timer_CambioEstado = millis();
  Timer_ReintentoBomba = millis();
}

void loop(void) {
  ElegantOTA.loop();
  /*
  if(millis() - t_debug > 1000){
  t_debug = millis();
  Serial.print("Estado: ");
  Serial.println(estadoActual);
  }
  */

  switch(estadoActual){

    case APAGADO_NORMAL://Parte de inmediato (si sensor == 1 ) enciende la bomba
      digitalWrite(Pump_Water, LOW);
      Sensor_WaterLevel = digitalRead(PinSensor_WaterLevel);
      if(Sensor_WaterLevel == 1){
        estadoActual = REGANDO;
        Timer_CambioEstado = millis();
        Timer_LecturaNivelAgua = millis();
        cont_Low = 0;
      }

      break;

    case APAGADO_EMERGENCIA: //Timer_ReintentoBomba
    //APAGADO POR SENSOR DE NIVEL EN LOW MIENTRAS ESTÁ FUNCIONANDO
    //queremos esperar 20 s antes de intentar reencender
      digitalWrite(Pump_Water, LOW);

      if(millis() - Timer_ReintentoBomba >= periodo_ReintentoBomba){
        Sensor_WaterLevel = digitalRead(PinSensor_WaterLevel);
        if(Sensor_WaterLevel == 1){
          estadoActual = REGANDO;
          Timer_CambioEstado = millis();
          Timer_LecturaNivelAgua = millis();
          cont_Low = 0;
        }
      }

    break;

    case REGANDO:  //Creamos acumulador que se renueve cuando el tiempo acumulado de riego llega a tiempoRiego (Para no sobre regar en caso de interrumpir un riego, regando solo el tiempo restante al volver)
      //No podemos hacer aqui el contador low 0, porque aunque se mantenga en este estado, en cada vuelta de loop es 
      //como si entrara nuevamente, asi que no acumularia y terminariamos regando en seco
      digitalWrite(Pump_Water, HIGH);  //Se revisó el agua al transicionar

      // Revisar nivel de agua periódicamente
      if(millis() - Timer_LecturaNivelAgua >= periodo_LecturaNivelAgua){
        Sensor_WaterLevel = digitalRead(PinSensor_WaterLevel);
        Timer_LecturaNivelAgua = millis();

        //Para pedir 2 lecturas low para detener: debemos tener variable lectura_Anterior_agua
        //En el condicional de abajo debe pedir que lectura anterior == lectura actual && lectura actual == 0  ..... cont_Low = cont_Low + 1;

        if(Sensor_WaterLevel == 0){
          cont_Low++;
        } else {
          cont_Low = 0;
        }

        if(cont_Low >= umbral_Low){
          digitalWrite(Pump_Water, LOW);
          estadoActual = APAGADO_EMERGENCIA;
          Sum_tiempoRiego += millis() - Timer_CambioEstado;
          Timer_ReintentoBomba = millis();
          break; //rompe el switch para no ejecutar el codigo de abajo y evitar que vaya a ESPERA
        }
      }

      // Revisar si terminó el tiempo de riego
      if(millis() - Timer_CambioEstado + Sum_tiempoRiego >= tiempoRiego){
        digitalWrite(Pump_Water, LOW);
        estadoActual = ESPERA;
        Sum_tiempoRiego = 0;
        Timer_CambioEstado = millis();
      }

      break;

    //periodo_LecturaNivelAgua

    /*No revisaremos el sensor durante el tiempo de espera, solo se mantendra apagado. Cuando el tiempo espera se cumpla se revisa el sensor, si este es 0 se manda a  apagado de emergencia (solo en ese momento) */
    case ESPERA:
      digitalWrite(Pump_Water, LOW);
      
      if(millis() - Timer_CambioEstado >= tiempoEspera){ //si negado del if and cond millis
        Sensor_WaterLevel = digitalRead(PinSensor_WaterLevel);
        if(Sensor_WaterLevel == 0){
          estadoActual = APAGADO_EMERGENCIA;
          Timer_ReintentoBomba = millis();
        }
        else {
          estadoActual = REGANDO;
          Timer_CambioEstado = millis();
          Timer_LecturaNivelAgua = millis();
          cont_Low = 0;
        }

      }

      break;
      //No explicitamos condicion de permanencia de estado porque al no cambiar variable hace loop el estado

  }
}

/* --- PROBLEMAS DETECTADOS EN LA FSM ---

Problema detectado:
1. ¿ Como evito que se pare el sistema por una leve oscilacion de agua en el sensor?
    Solución: Exigir 2 valores consecutivos del sensor antes de tomar acción  
    -> 2 Variables: actualSensorValue y prevSensorValue, muestras separadas por 500 ms. Si son iguales se considera valor valido. 
   Conclusión: SOLAMENTE EN "REGANDO "COMPROBAREMOS LOS LOW CON 2 MUESTRAS separadas por 500 ms, PARA EVITAR FALSAS EMERGENCIAS.


OTRAS CONSIDERACIONES:
- Cubrir el Edge case de overflow de millis dal 49 día ...En transicion a emergencia Sum_tiempoRiego += millis() - Timer_CambioEstado; ??? no entiendo bien esto epro lo dejo aca (puede que sean mas de una cosa)
- Se puede actualizar fácilmente `tiempoRiego` y `tiempoEspera` según NTP sin modificar FSM
- Break en switch solo evita ejecutar código de abajo si se apaga por sensor; no protege contra coincidencia de timers si no se apaga
- Hacer watchdog y watchdog de actuador (si la bomba lleva x ej 3 min encendida x bug, apagar si o si (imagen en wsp))
- Reconexión WiFi (y manejo de otros errores)
*/


