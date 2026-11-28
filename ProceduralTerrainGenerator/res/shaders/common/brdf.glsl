//Lighting terms shared by the lit shaders (terrain, plants)

//Blinn-Phong highlight of the sun, sharper and stronger on smooth surfaces (wet sand, polished rock, snow crust, waxy leaves); rough
//surfaces keep a faint sheen. Times the specular strength of the material and the sunlight
//@param toLight, toViewer - unit vectors from the surface
float blinnPhongSpecular(vec3 n, vec3 toLight, vec3 toViewer, float roughness)
{
    float smoothness = 1.0 - roughness;
    float shininess = exp2(1.0 + 10.0 * smoothness);
    vec3 h = normalize(toLight + toViewer);
    return smoothness * pow(max(dot(n, h), 0.0), shininess);
}
